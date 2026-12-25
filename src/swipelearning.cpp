#include "swipelearning.h"

#include <algorithm>

namespace pd {

namespace {
constexpr size_t kMaxWords = 2000, kMaxPreferences = 1000;
constexpr int kMaxCount = 3;
// In SwipeWord::score. One correction decides between words the swipe fits about equally; even three don't
// beat a swipe that clearly fits another word.
constexpr float kPreferenceBonus = 1.2f;
constexpr float kRejectedPenalty = 3.0f;

void appendUtf8(std::string& out, std::wstring_view text) {
    for (const wchar_t w : text) {
        const unsigned c = static_cast<unsigned>(w);
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | c >> 6);
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | (c >> 12 & 0x0F));
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
}
}  // namespace

void SwipeLearning::parse(std::string_view utf8) {
    m_words.clear();
    m_preferences.clear();
    const std::wstring text = swipeFromUtf8(utf8);
    for (size_t pos = 0; pos < text.size();) {
        const size_t end = std::min(text.find(L'\n', pos), text.size());
        std::wstring_view line(text.data() + pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
        std::vector<std::wstring_view> parts;
        for (;;) {
            const size_t tab = line.find(L'\t');
            parts.push_back(line.substr(0, tab));
            if (tab == std::wstring_view::npos) break;
            line.remove_prefix(tab + 1);
        }
        if (parts.size() == 2 && parts[0] == L"word") {
            addWord(parts[1]);
        } else if (parts.size() == 4 && parts[0] == L"prefer" && parts[3].size() == 1) {
            const int count = std::clamp(static_cast<int>(parts[3][0] - L'0'), 1, kMaxCount);
            for (int i = 0; i < count; ++i) correct(parts[1], parts[2]);
        }
    }
}

std::string SwipeLearning::serialize() const {
    std::string out;
    for (const std::wstring& w : m_words) {
        out += "word\t";
        appendUtf8(out, w);
        out += '\n';
    }
    for (const Preference& p : m_preferences) {
        out += "prefer\t";
        appendUtf8(out, p.chosen);
        out += '\t';
        appendUtf8(out, p.replaced);
        out += '\t';
        out += static_cast<char>('0' + p.count);
        out += '\n';
    }
    return out;
}

void SwipeLearning::correct(std::wstring_view chosenText, std::wstring_view replacedText) {
    const std::wstring chosen = swipeLower(chosenText), replaced = swipeLower(replacedText);
    if (chosen.empty() || replaced.empty() || chosen == replaced) return;
    for (auto p = m_preferences.begin(); p != m_preferences.end(); ++p) {
        if (p->chosen == chosen && p->replaced == replaced) {
            p->count = std::min(p->count + 1, kMaxCount);
            return;
        }
        if (p->chosen == replaced && p->replaced == chosen) {
            if (--p->count == 0) m_preferences.erase(p);
            return;
        }
    }
    if (m_preferences.size() >= kMaxPreferences) m_preferences.erase(m_preferences.begin());
    m_preferences.push_back({chosen, replaced, 1});
}

bool SwipeLearning::addWord(std::wstring_view word) {
    if (word.empty() || std::find(m_words.begin(), m_words.end(), word) != m_words.end()) return false;
    if (m_words.size() >= kMaxWords) m_words.erase(m_words.begin());
    m_words.emplace_back(word);
    return true;
}

void SwipeLearning::rerank(std::vector<SwipeWord>& found, std::wstring_view rejected) const {
    std::vector<std::wstring> texts;
    for (const SwipeWord& w : found) texts.push_back(swipeLower(w.text));
    const auto indexOf = [&](const std::wstring& text) {
        return static_cast<size_t>(std::find(texts.begin(), texts.end(), text) - texts.begin());
    };
    for (const Preference& p : m_preferences) {
        const size_t chosen = indexOf(p.chosen);
        if (chosen == texts.size() || indexOf(p.replaced) == texts.size()) continue;
        found[chosen].score += kPreferenceBonus * static_cast<float>(p.count);
    }
    if (!rejected.empty()) {
        if (const size_t i = indexOf(swipeLower(rejected)); i < found.size()) found[i].score -= kRejectedPenalty;
    }
    std::stable_sort(found.begin(), found.end(), [](const SwipeWord& a, const SwipeWord& b) { return a.score > b.score; });
}

}  // namespace pd
