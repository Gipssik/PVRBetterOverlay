#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "keyboardlayout.h"
#include "swipetyper.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static int keyOf(uint16_t vk) {
    const auto& keys = keyboardKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i].vk == vk) return static_cast<int>(i);
    }
    return -1;
}

static std::vector<SwipePoint> through(const char* vks) {
    std::vector<SwipePoint> out;
    for (; *vks; ++vks) {
        const KeyDef& k = keyboardKeys()[keyOf(static_cast<uint16_t>(*vks))];
        out.push_back({k.x + k.w / 2, k.y + k.h / 2});
    }
    return out;
}

static std::wstring first(SwipeTyper& typer, const char* vks, bool shift, bool caps) {
    typer.submit({through(vks), nullptr, shift, caps, {}, {}});
    SwipeTyper::Result r;
    for (int i = 0; i < 2000; ++i) {
        if (typer.poll(r)) return r.words.empty() ? L"" : r.words.front();
        Sleep(5);
    }
    return L"(timeout)";
}

static std::wstring unknown(SwipeTyper& typer, const wchar_t* word) {
    typer.check(word, nullptr);
    typer.submit({through("HELO"), nullptr, false, false, {}, {}});  // something always answers after it
    SwipeTyper::Result r;
    for (int i = 0; i < 2000; ++i) {
        if (typer.poll(r)) {
            if (r.unknown.empty()) return {};
            while (!typer.poll(r) || !r.unknown.empty()) Sleep(1);
            return word;
        }
        Sleep(5);
    }
    return L"(timeout)";
}

// Added words and corrections work at once and are there the next time.
static void remembers(uintptr_t english) {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    const std::wstring store = std::wstring(dir) + L"pvrbo_swipe_test_" + std::to_wstring(GetCurrentProcessId()) + L".txt";
    {
        SwipeTyper typer;
        typer.setStore(store);
        typer.setLayout(english);
        CHECK(unknown(typer, L"hello").empty());
        CHECK(unknown(typer, L"pimaxian") == L"pimaxian");
        typer.addWord(L"pimaxian");
        CHECK(unknown(typer, L"pimaxian").empty());
        CHECK(first(typer, "PIMAXIAN", false, false) == L"pimaxian");
        CHECK(first(typer, "OF", false, false) == L"of");
        for (int i = 0; i < 3; ++i) typer.correct(L"off", L"of");
        CHECK(first(typer, "OF", false, false) == L"off");
    }
    {
        SwipeTyper typer;
        typer.setStore(store);
        typer.setLayout(english);
        CHECK(first(typer, "PIMAXIAN", false, false) == L"pimaxian");
        CHECK(first(typer, "OF", false, false) == L"off");
    }
    CHECK(DeleteFileW(store.c_str()));
}

int main() {
    {
        SwipeTyper unused;  // never started: nothing to stop
        CHECK(!unused.isLetter(keyOf('H')));
    }
    // LoadKeyboardLayout would add a language to the user's list, so only layouts that are there are tried.
    HKL layouts[32] = {};
    const int count = GetKeyboardLayoutList(32, layouts);
    SwipeTyper typer;
    int tried = 0;
    for (int i = 0; i < count; ++i) {
        const auto id = reinterpret_cast<uintptr_t>(layouts[i]);
        const WORD language = PRIMARYLANGID(LOWORD(id));
        typer.setLayout(id);
        CHECK(!typer.isLetter(-1) && !typer.isLetter(keyOf(VK_SPACE)) && !typer.isLetter(keyOf('5')) && !typer.isLetter(keyOf(VK_BACK)));
        if (LOWORD(id) == MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US) && HIWORD(id) == LOWORD(id)) {  // QWERTY
            ++tried;
            CHECK(typer.isLetter(keyOf('H')) && !typer.isLetter(keyOf(VK_OEM_1)));
            CHECK(first(typer, "HELO", false, false) == L"hello");
            CHECK(first(typer, "HELO", true, false) == L"Hello");
            CHECK(first(typer, "HELO", false, true) == L"HELLO");
            CHECK(first(typer, "HELO", true, true) == L"hELLO");
            remembers(id);
        } else if (language == LANG_UKRAINIAN) {
            ++tried;
            CHECK(typer.isLetter(keyOf(VK_OEM_1)));                              // ж
            CHECK(first(typer, "GHBDSN", false, false) == L"привіт");
            CHECK(first(typer, "GHBDSN", true, false) == L"Привіт");
        } else if (language != LANG_ENGLISH) {
            CHECK(!typer.isLetter(keyOf('H')));
        }
    }
    std::printf("%d of %d layouts tried\n", tried, count);
    if (g_failures == 0) std::printf("all swipe typer tests passed\n");
    return g_failures == 0 ? 0 : 1;
}
