#include <cstdio>

#include "handsfree.h"

using namespace pd;
using Event = HandsFreeButton::Event;
using Stage = HandsFreeButton::Stage;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

// Holds both buttons from `from` to `to` at 90 Hz; returns the first event other than None (and when).
static Event hold(HandsFreeButton& b, double from, double to, bool visible = true, double* at = nullptr) {
    for (double t = from; t <= to + 1e-9; t += 1.0 / 90) {
        const Event e = b.update(true, visible, t);
        if (e != Event::None) {
            if (at) *at = t;
            return e;
        }
    }
    return Event::None;
}

static void quickPressClicks() {
    HandsFreeButton b;
    CHECK(hold(b, 0.0, 0.3) == Event::None);
    CHECK(!b.showRings(0.15));  // no rings for a quick click
    CHECK(b.showRings(0.3));
    CHECK(b.update(false, true, 0.31) == Event::Click);
    CHECK(b.stage() == Stage::Idle);
}

static void holdingOneSecondTogglesOnRelease() {
    HandsFreeButton b;
    CHECK(hold(b, 0.0, 1.5) == Event::None);
    CHECK(b.stage() == Stage::ToggleArmed);
    CHECK(b.innerProgress(1.5) == 1.0f);
    CHECK(b.outerProgress(1.5) > 0.45f && b.outerProgress(1.5) < 0.55f);  // half of the 1..2 s
    CHECK(b.update(false, true, 1.6) == Event::Toggle);
}

static void holdingThreeSecondsHoldsDown() {
    HandsFreeButton b;
    double at = 0;
    CHECK(hold(b, 0.0, 4.0, true, &at) == Event::HoldStart);
    CHECK(at >= HandsFreeButton::kHoldSeconds && at < HandsFreeButton::kHoldSeconds + 0.05);
    CHECK(b.stage() == Stage::Holding);
    CHECK(hold(b, at, 6.0) == Event::None);  // stays held
    CHECK(b.update(false, true, 6.1) == Event::HoldEnd);
    CHECK(b.stage() == Stage::Idle);
}

static void pressWhileHiddenShowsAtOnce() {
    HandsFreeButton b;
    CHECK(b.update(true, false, 0.0) == Event::Show);
    // Nothing more until let go, even though the overlay is now visible and the buttons stay down for long.
    CHECK(hold(b, 0.01, 5.0, true) == Event::None);
    CHECK(!b.showRings(2.0));
    CHECK(b.update(false, true, 5.1) == Event::None);
    CHECK(b.stage() == Stage::Idle);
    // The next press is a normal one again.
    CHECK(hold(b, 6.0, 6.2) == Event::None);
    CHECK(b.update(false, true, 6.25) == Event::Click);
}

static void hiddenMidPressDoesNothing() {
    HandsFreeButton b;
    CHECK(hold(b, 0.0, 0.5) == Event::None);
    CHECK(b.update(true, false, 0.6) == Event::None);
    CHECK(b.update(false, false, 0.7) == Event::None);
    CHECK(b.stage() == Stage::Idle);
}

static void hiddenWhileHoldingLetsGo() {
    HandsFreeButton b;
    CHECK(hold(b, 0.0, 3.5) == Event::HoldStart);
    CHECK(b.update(true, false, 3.6) == Event::HoldEnd);
    CHECK(b.update(true, true, 3.7) == Event::None);  // still the same press
    CHECK(b.update(false, true, 3.8) == Event::None);
    CHECK(b.stage() == Stage::Idle);
}

static void cancelEndsAHold() {
    HandsFreeButton b;
    CHECK(hold(b, 0.0, 3.5) == Event::HoldStart);
    CHECK(b.cancel() == Event::HoldEnd);
    CHECK(b.stage() == Stage::Idle);
    CHECK(b.cancel() == Event::None);
}

int main() {
    quickPressClicks();
    holdingOneSecondTogglesOnRelease();
    holdingThreeSecondsHoldsDown();
    pressWhileHiddenShowsAtOnce();
    hiddenMidPressDoesNothing();
    hiddenWhileHoldingLetsGo();
    cancelEndsAHold();
    if (g_failures == 0) std::printf("handsfree_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
