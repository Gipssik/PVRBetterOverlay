#include "swipetyper.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string_view>

#include "keyboardlayout.h"
#include "log.h"
#include "swipelearning.h"

namespace pd {

namespace {
struct WordList {
    WORD language;  // PRIMARYLANGID
    const wchar_t* words;
    const wchar_t* pairs;
};
constexpr WordList kLists[] = {{LANG_ENGLISH, L"SWIPE_EN", L"SWIPE_EN_PAIRS"},
                                {LANG_UKRAINIAN, L"SWIPE_UK", L"SWIPE_UK_PAIRS"}};
// Enough for a word the user picked once to be found again, and moved up.
constexpr size_t kCandidates = 12;

std::string_view resourceText(const wchar_t* name) {
    const HRSRC found = FindResourceW(nullptr, name, RT_RCDATA);
    const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
    const void* data = loaded ? LockResource(loaded) : nullptr;
    if (!data) return {};
    return {static_cast<const char*>(data), SizeofResource(nullptr, found)};
}

// The letter each key types without Shift, 0 for the others.
std::vector<wchar_t> lettersOf(HKL layout) {
    const auto& keys = keyboardKeys();
    std::vector<wchar_t> out(keys.size(), 0);
    for (size_t i = 0; i < keys.size(); ++i) {
        const KeyDef& k = keys[i];
        if (k.label || k.icon || k.kind != KeyKind::Normal) continue;
        const BYTE state[256] = {};
        wchar_t buf[8] = {};
        // Flag 4: leave the thread's dead-key state alone.
        const int n = ToUnicodeEx(k.vk, MapVirtualKeyExW(k.vk, MAPVK_VK_TO_VSC, layout), state, buf, 8, 4, layout);
        if (n == 1 && IsCharAlphaW(buf[0])) out[i] = buf[0];
    }
    return out;
}

std::string readStore(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

void writeStore(const std::wstring& path, const std::string& text) {
    if (path.empty()) return;
    // Through a second file, so a crash midway doesn't lose what was there.
    const std::wstring temp = path + L".new";
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f << text;
        if (!f.flush()) {
            LOG("swipe typing: couldn't write %ls", temp.c_str());
            return;
        }
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        LOG("swipe typing: couldn't replace %ls (%lu)", path.c_str(), GetLastError());
    }
}

std::wstring inCase(std::wstring word, bool shift, bool caps) {
    // Caps Lock: all capitals. Shift: the first letter (with Caps Lock, only the others, as on the keys).
    if (word.empty()) return word;
    if (caps) CharUpperBuffW(word.data(), static_cast<DWORD>(word.size()));
    if (shift && caps) CharLowerBuffW(word.data(), 1);
    if (shift && !caps) CharUpperBuffW(word.data(), 1);
    return word;
}
}  // namespace

SwipeTyper::~SwipeTyper() {
    {
        std::lock_guard lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_one();
    if (m_thread.joinable()) m_thread.join();
}

void SwipeTyper::setLayout(uintptr_t layout) {
    if (layout == m_layout) return;
    m_layout = layout;
    m_letters.clear();
    m_language = -1;
    const WORD language = PRIMARYLANGID(LOWORD(layout));
    for (size_t i = 0; i < std::size(kLists); ++i) {
        if (kLists[i].language == language) m_language = static_cast<int>(i);
    }
    if (m_language < 0) return;
    m_letters = lettersOf(reinterpret_cast<HKL>(layout));
    Job job;
    job.language = m_language;
    const auto& keys = keyboardKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        if (m_letters[i]) job.keys.push_back({m_letters[i], {keys[i].x + keys[i].w / 2, keys[i].y + keys[i].h / 2}});
    }
    push(std::move(job));
}

void SwipeTyper::submit(Request request) {
    if (m_language < 0) return;
    Job job;
    job.language = m_language;
    job.kind = Job::Kind::Swipe;
    job.request = std::move(request);
    push(std::move(job));
}

void SwipeTyper::check(std::wstring word, HWND target) {
    if (m_language < 0) return;
    Job job;
    job.language = m_language;
    job.kind = Job::Kind::Check;
    job.word = std::move(word);
    job.request.target = target;
    push(std::move(job));
}

void SwipeTyper::addWord(std::wstring word) {
    if (m_language < 0) return;
    Job job;
    job.language = m_language;
    job.kind = Job::Kind::AddWord;
    job.word = std::move(word);
    push(std::move(job));
}

void SwipeTyper::correct(std::wstring chosen, std::wstring replaced) {
    if (m_language < 0) return;
    Job job;
    job.language = m_language;
    job.kind = Job::Kind::Correct;
    job.word = std::move(chosen);
    job.replaced = std::move(replaced);
    push(std::move(job));
}

bool SwipeTyper::poll(Result& out) {
    std::lock_guard lock(m_mutex);
    if (m_results.empty()) return false;
    out = std::move(m_results.front());
    m_results.erase(m_results.begin());
    return true;
}

void SwipeTyper::push(Job job) {
    {
        std::lock_guard lock(m_mutex);
        m_jobs.push_back(std::move(job));
    }
    m_wake.notify_one();
    if (!m_thread.joinable()) m_thread = std::thread([this] { run(); });
}

void SwipeTyper::run() {
    SetThreadDescription(GetCurrentThread(), L"swipe typing");
    SwipeDecoder decoders[std::size(kLists)];
    bool loaded[std::size(kLists)] = {};
    SwipeLearning learning;
    if (!m_store.empty()) learning.parse(readStore(m_store));
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [this] { return m_quit || !m_jobs.empty(); });
            if (m_quit) return;
            job = std::move(m_jobs.front());
            m_jobs.erase(m_jobs.begin());
        }
        SwipeDecoder& decoder = decoders[job.language];
        if (!job.keys.empty()) decoder.setKeys(std::move(job.keys));
        if (!loaded[job.language]) {
            loaded[job.language] = true;
            const ULONGLONG start = GetTickCount64();
            const size_t count = decoder.loadWords(resourceText(kLists[job.language].words));
            decoder.loadPairs(resourceText(kLists[job.language].pairs));
            decoder.addWords(learning.words());
            LOG("swipe typing: %zu words (%ls) in %llu ms", count, kLists[job.language].words, GetTickCount64() - start);
        }
        Result result;
        result.target = job.request.target;
        switch (job.kind) {
            case Job::Kind::Layout: continue;
            case Job::Kind::AddWord:
                if (learning.addWord(job.word)) writeStore(m_store, learning.serialize());
                decoder.addWords({&job.word, 1});
                continue;
            case Job::Kind::Correct:
                learning.correct(job.word, job.replaced);
                writeStore(m_store, learning.serialize());
                continue;
            case Job::Kind::Check:
                if (decoder.contains(job.word)) continue;
                result.unknown = std::move(job.word);
                break;
            case Job::Kind::Swipe: {
                std::vector<SwipeWord> found = decoder.decode(job.request.path, kCandidates, job.request.previous);
                learning.rerank(found, job.request.rejected);
                for (SwipeWord& w : found) {
                    std::wstring word = inCase(std::move(w.text), job.request.shift, job.request.caps);
                    // "Mark" and "mark" are the same with Shift.
                    if (std::find(result.words.begin(), result.words.end(), word) == result.words.end()) result.words.push_back(std::move(word));
                }
                break;
            }
        }
        std::lock_guard lock(m_mutex);
        m_results.push_back(std::move(result));
    }
}

}  // namespace pd
