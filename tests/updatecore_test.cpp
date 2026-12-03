#include <cmath>
#include <cstdio>

#include "keyboardlayout.h"
#include "updatecore.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static void testVersions() {
    CHECK((parseVersion("v1.2.3") == Version{1, 2, 3}));
    CHECK((parseVersion("0.10.0") == Version{0, 10, 0}));
    CHECK((parseVersion("V2.0") == Version{2, 0, 0}));
    CHECK((parseVersion("1.4.2-beta.1") == Version{1, 4, 2}));
    CHECK(!parseVersion("latest"));
    CHECK(!parseVersion("v3"));
    CHECK(!parseVersion(""));
    CHECK(*parseVersion("0.10.0") > *parseVersion("0.9.9"));
    CHECK(*parseVersion("1.0.0") > *parseVersion("0.99.99"));
    CHECK(*parseVersion("0.2.0") == *parseVersion("v0.2"));
    CHECK(toString({0, 2, 1}) == "0.2.1");
}

static void testReleaseNotes() {
    const std::wstring body =
        L"## What's Changed\r\n"
        L"* Virtual keyboard by @someone in https://github.com/x/y/pull/3\r\n"
        L"* **Auto-update** from GitHub\r\n"
        L"\r\n"
        L"**Full Changelog**: https://github.com/x/y/compare/v0.1.1...v0.2.0\r\n";
    const auto lines = releaseNoteLines(body, 10);
    CHECK(lines.size() == 3);
    if (lines.size() == 3) {
        CHECK(lines[0] == L"What's Changed");
        CHECK(lines[1] == L"• Virtual keyboard");
        CHECK(lines[2] == L"• Auto-update from GitHub");
    }
    CHECK(releaseNoteLines(body, 1).size() == 1);
    CHECK(releaseNoteLines(L"", 5).empty());
    CHECK(releaseNoteLines(L"single line", 5).size() == 1);
}

static void testKeyboardLayout() {
    const auto& keys = keyboardKeys();
    CHECK(keys.size() > 80);

    // Every row spans the full width exactly.
    for (const float rowY : {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f}) {
        float width = 0;
        for (const auto& k : keys) {
            if (k.y == rowY) width += k.w;
        }
        CHECK(std::fabs(width - kKeyboardUnitsW) < 1e-4f);
    }
    // Each key's center hits that key, and no two keys overlap.
    for (size_t i = 0; i < keys.size(); ++i) {
        const auto& k = keys[i];
        CHECK(keyAt(k.x + k.w / 2, k.y + k.h / 2) == static_cast<int>(i));
        CHECK(k.x >= 0 && k.x + k.w <= kKeyboardUnitsW + 1e-4f && k.y + k.h <= kKeyboardUnitsH + 1e-4f);
        CHECK(k.label || k.icon || k.vk != 0);
    }
    CHECK(keyAt(-0.1f, 2.5f) == -1);
    CHECK(keyAt(8.0f, 6.1f) == -1);
    // The short function row has no dead band below it.
    CHECK(keyAt(0.5f, 0.9f) == 0);
    // One language key, next to Space.
    int language = -1, languageCount = 0;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i].kind == KeyKind::Language) {
            language = static_cast<int>(i);
            ++languageCount;
        }
    }
    CHECK(languageCount == 1);
    CHECK(language >= 0 && keys[language + 1].vk == 0x20);
}

int main() {
    testVersions();
    testReleaseNotes();
    testKeyboardLayout();
    if (g_failures) {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("updatecore_test: all passed\n");
    return 0;
}
