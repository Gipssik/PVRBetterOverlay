#include <cmath>
#include <cstdio>

#include "windowmatch.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

static void exactTitleWins() {
    const std::vector<WindowKey> saved{{L"chrome.exe", L"Chrome_WidgetWin_1", L"YouTube"}};
    const std::vector<WindowKey> open{{L"chrome.exe", L"Chrome_WidgetWin_1", L"Gmail"},
                                      {L"chrome.exe", L"Chrome_WidgetWin_1", L"YouTube"}};
    const auto m = matchWindows(saved, open, {false, false});
    CHECK(m.size() == 1 && m[0] == 1);
}

static void soleWindowOfTheAppMatchesDespiteTitle() {
    const std::vector<WindowKey> saved{{L"discord.exe", L"Chrome_WidgetWin_1", L"#general - Discord"}};
    const std::vector<WindowKey> open{{L"notepad.exe", L"Notepad", L"notes"},
                                      {L"discord.exe", L"Chrome_WidgetWin_1", L"Friends - Discord"}};
    CHECK(matchWindows(saved, open, {false, false})[0] == 1);
}

static void ambiguousLooseMatchIsLeftAlone() {
    const std::vector<WindowKey> saved{{L"chrome.exe", L"Chrome_WidgetWin_1", L"YouTube"}};
    const std::vector<WindowKey> open{{L"chrome.exe", L"Chrome_WidgetWin_1", L"Gmail"},
                                      {L"chrome.exe", L"Chrome_WidgetWin_1", L"News"}};
    CHECK(matchWindows(saved, open, {false, false})[0] == -1);
}

static void classMustMatch() {
    const std::vector<WindowKey> saved{{L"app.exe", L"MainWindow", L"App"}};
    const std::vector<WindowKey> open{{L"app.exe", L"SplashWindow", L"App"}};
    CHECK(matchWindows(saved, open, {false})[0] == -1);
}

static void takenWindowsAreSkipped() {
    const std::vector<WindowKey> saved{{L"app.exe", L"W", L"A"}};
    const std::vector<WindowKey> open{{L"app.exe", L"W", L"A"}, {L"app.exe", L"W", L"B"}};
    // The exact one is already bound to another entry: the remaining window is the only one left.
    CHECK(matchWindows(saved, open, {true, false})[0] == 1);
}

static void exactMatchesAreNotStolenByLooseOnes() {
    // Entry 0 would loosely take the only free window if served first; entry 1 matches it exactly.
    const std::vector<WindowKey> saved{{L"app.exe", L"W", L"old title"}, {L"app.exe", L"W", L"B"}};
    const std::vector<WindowKey> open{{L"app.exe", L"W", L"B"}};
    const auto m = matchWindows(saved, open, {false});
    CHECK(m[0] == -1);
    CHECK(m[1] == 0);
}

static void twoEntriesOneWindow() {
    const std::vector<WindowKey> saved{{L"app.exe", L"W", L"x"}, {L"app.exe", L"W", L"y"}};
    const std::vector<WindowKey> open{{L"app.exe", L"W", L"z"}};
    const auto m = matchWindows(saved, open, {false});
    CHECK(m[0] == 0);
    CHECK(m[1] == -1);
}

// OBS: the main window and its undocked chat share a class.
static void closedPanelDoesntTakeTheMainWindow() {
    const std::vector<WindowKey> saved{{L"obs64.exe", L"Qt6111QWindowIcon", L"Chat", true}};
    const std::vector<WindowKey> open{{L"obs64.exe", L"Qt6111QWindowIcon", L"OBS Studio 33.0.3 - Profile: Main", false}};
    CHECK(matchWindows(saved, open, {false})[0] == -1);
}

static void panelMatchesByTitle() {
    const std::vector<WindowKey> saved{{L"obs64.exe", L"Qt6111QWindowIcon", L"OBS Studio - Profile: Old", false},
                                       {L"obs64.exe", L"Qt6111QWindowIcon", L"Chat", true}};
    const std::vector<WindowKey> open{{L"obs64.exe", L"Qt6111QWindowIcon", L"Chat", true},
                                      {L"obs64.exe", L"Qt6111QWindowIcon", L"OBS Studio - Profile: New", false},
                                      {L"obs64.exe", L"Qt6111QWindowIcon", L"Stats", true}};
    const auto m = matchWindows(saved, open, {false, false, false});
    CHECK(m[0] == 1);  // the main window, found by the loose rule: panels don't count as rivals
    CHECK(m[1] == 0);
}

static void otherPanelIsNotTaken() {
    const std::vector<WindowKey> saved{{L"obs64.exe", L"Qt6111QWindowIcon", L"Chat", true}};
    const std::vector<WindowKey> open{{L"obs64.exe", L"Qt6111QWindowIcon", L"Stats", true}};
    CHECK(matchWindows(saved, open, {false})[0] == -1);
}

static void placesRightOfTheScreens() {
    const float c = placeBeside({-0.5f, 0.5f}, 0.4f, 0.05f, {});
    CHECK(near(c, 0.5f + 0.05f + 0.2f));
}

static void prefersTheNearerSide() {
    // Screens off to the right: the left side is nearer to straight ahead.
    const float c = placeBeside({-0.2f, 0.9f}, 0.4f, 0.05f, {});
    CHECK(near(c, -0.2f - 0.05f - 0.2f));
}

static void skipsTakenSpans() {
    // Right side taken next to the screens: the left side is now nearer.
    const float c = placeBeside({-0.5f, 0.5f}, 0.4f, 0.05f, {{0.55f, 0.95f}});
    CHECK(near(c, -0.75f));
    // Both sides taken: the right one continues past the window there.
    const float d = placeBeside({-0.5f, 0.5f}, 0.4f, 0.05f, {{0.55f, 0.95f}, {-0.95f, -0.55f}});
    CHECK(near(d, 0.95f + 0.05f + 0.2f));
}

static void fitsIntoAGap() {
    // A window far to the right leaves room right next to the screens.
    const float c = placeBeside({-0.5f, 0.5f}, 0.3f, 0.05f, {{1.2f, 1.6f}, {-1.6f, -0.52f}});
    CHECK(near(c, 0.55f + 0.15f));
}

int main() {
    closedPanelDoesntTakeTheMainWindow();
    panelMatchesByTitle();
    otherPanelIsNotTaken();
    exactTitleWins();
    soleWindowOfTheAppMatchesDespiteTitle();
    ambiguousLooseMatchIsLeftAlone();
    classMustMatch();
    takenWindowsAreSkipped();
    exactMatchesAreNotStolenByLooseOnes();
    twoEntriesOneWindow();
    placesRightOfTheScreens();
    prefersTheNearerSide();
    skipsTakenSpans();
    fitsIntoAGap();
    if (g_failures) {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("windows_test: all passed\n");
    return 0;
}
