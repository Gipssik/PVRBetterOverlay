#include <cstdio>

#include "idle.h"

using namespace pd;
using Action = IdleMonitor::Action;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static IdleSample still(double t, bool mounted = false) {
    IdleSample s;
    s.now = t;
    s.orientationValid = true;
    s.positionValid = true;
    s.position = {0.1f, 1.2f, -0.3f};
    s.mounted = mounted;
    return s;
}

static IdleSample turned(double t, float degrees) {
    IdleSample s = still(t);
    s.orientation = quatFromYaw(degToRad(degrees));
    return s;
}

// Runs from `from` to `to` at 10 Hz, returning the first non-None action and when it happened.
static Action runStill(IdleMonitor& m, double from, double to, double* at = nullptr) {
    for (double t = from; t <= to + 1e-9; t += 0.1) {
        const Action a = m.update(still(t));
        if (a != Action::None) {
            if (at) *at = t;
            return a;
        }
    }
    return Action::None;
}

static void stillHeadsetBlanksAfterTimeout() {
    IdleMonitor m;
    m.setTimeout(120);
    double at = 0;
    CHECK(runStill(m, 0, 119.9) == Action::None);
    CHECK(runStill(m, 120, 130, &at) == Action::ScreenOff);
    CHECK(at >= 120 && at < 120.2);
    CHECK(m.screenOff());
    CHECK(runStill(m, 130, 600) == Action::None);  // sent once, not repeated
}

static void trackingNoiseIsNotActivity() {
    IdleMonitor m;
    m.setTimeout(60);
    Action first = Action::None;
    for (int i = 0; i <= 700 && first == Action::None; ++i) {
        IdleSample s = turned(i * 0.1, (i % 2 ? 0.4f : -0.4f));
        s.position.x += (i % 3) * 0.004f;
        first = m.update(s);
    }
    CHECK(first == Action::ScreenOff);
}

static void headMovementKeepsScreenOnAndWakesIt() {
    IdleMonitor m;
    m.setTimeout(120);
    CHECK(runStill(m, 0, 100) == Action::None);
    CHECK(m.update(turned(100.1, 5)) == Action::None);  // activity restarts the timer
    // Turning back to yaw 0 at 100.2 is activity again; nothing blanks before 220.2.
    CHECK(runStill(m, 100.2, 219) == Action::None);
}

static void wakesOnMovementAfterBlank() {
    IdleMonitor m;
    m.setTimeout(10);
    CHECK(runStill(m, 0, 20) == Action::ScreenOff);
    CHECK(m.update(turned(25, 3)) == Action::ScreenOn);
    CHECK(!m.screenOff());
    CHECK(m.update(turned(25.1, 3)) == Action::None);
}

static void wakesOnPositionChange() {
    IdleMonitor m;
    m.setTimeout(10);
    CHECK(runStill(m, 0, 20) == Action::ScreenOff);
    IdleSample s = still(21);
    s.position.y += 0.05f;  // lifted off the desk
    CHECK(m.update(s) == Action::ScreenOn);
}

static void wakesOnControllerAndMount() {
    IdleMonitor m;
    m.setTimeout(10);
    CHECK(runStill(m, 0, 20) == Action::ScreenOff);
    IdleSample s = still(21);
    s.userInput = true;
    CHECK(m.update(s) == Action::ScreenOn);

    CHECK(runStill(m, 21.1, 40) == Action::ScreenOff);
    CHECK(m.update(still(41, true)) == Action::ScreenOn);
    // Staying mounted but perfectly still (sensor covered on a desk) still blanks.
    double at = 0;
    Action a = Action::None;
    for (double t = 41.1; t < 60 && a == Action::None; t += 0.1) {
        a = m.update(still(t, true));
        at = t;
    }
    CHECK(a == Action::ScreenOff);
    CHECK(at >= 51 && at < 51.2);
}

static void regainingPositionalTrackingIsNotMovement() {
    IdleMonitor m;
    m.setTimeout(10);
    IdleSample s = still(0);
    s.positionValid = false;
    s.position = {};
    CHECK(m.update(s) == Action::None);
    IdleSample back = still(1);  // position jumps from "unknown" to a real value
    CHECK(m.update(back) == Action::None);
    CHECK(runStill(m, 1.1, 12) == Action::ScreenOff);
}

static void lostTrackingNeitherWakesNorBlocksBlank() {
    IdleMonitor m;
    m.setTimeout(10);
    IdleSample lost;
    double t = 0;
    Action a = Action::None;
    for (; t < 15 && a == Action::None; t += 0.1) {
        lost.now = t;
        a = m.update(lost);
    }
    CHECK(a == Action::ScreenOff);
    // Tracking returns with some pose: that's a new reference, not movement.
    CHECK(m.update(turned(t + 1, 40)) == Action::None);
    CHECK(m.screenOff());
}

static void disablingTimeoutWakes() {
    IdleMonitor m;
    m.setTimeout(10);
    CHECK(runStill(m, 0, 20) == Action::ScreenOff);
    m.setTimeout(0);
    CHECK(m.update(still(21)) == Action::ScreenOn);
    CHECK(runStill(m, 21.1, 500) == Action::None);
}

static void startsFromKnownOffState() {
    IdleMonitor m;
    m.setTimeout(120);
    m.assumeScreenOff(true);  // e.g. the overlay restarted while the screen was off
    CHECK(runStill(m, 0, 300) == Action::None);
    CHECK(m.update(turned(301, 10)) == Action::ScreenOn);
}

int main() {
    stillHeadsetBlanksAfterTimeout();
    trackingNoiseIsNotActivity();
    headMovementKeepsScreenOnAndWakesIt();
    wakesOnMovementAfterBlank();
    wakesOnPositionChange();
    wakesOnControllerAndMount();
    regainingPositionalTrackingIsNotMovement();
    lostTrackingNeitherWakesNorBlocksBlank();
    disablingTimeoutWakes();
    startsFromKnownOffState();
    if (g_failures == 0) std::printf("idle_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
