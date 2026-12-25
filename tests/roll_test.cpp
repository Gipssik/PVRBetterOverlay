#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "widgets/rollgrab.h"

using namespace pd;
using namespace pd::widgets;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static bool nearly(float a, float b) { return std::fabs(a - b) < 1e-3f; }

static void tiltIsMeasuredAroundTheRay() {
    float a = 9;
    for (const float yaw : {0.0f, 1.2f, -2.5f}) {
        for (const float pitch : {0.0f, 0.6f, -0.8f}) {
            const Quat aim = quatFromYaw(yaw) * quatFromAxisAngle({1, 0, 0}, pitch);
            const Vec3 dir = rotate(aim, {0, 0, -1});
            CHECK(tiltAround(aim, dir, a) && nearly(a, 0));  // pointing elsewhere is not turning
            // Around +Z (towards the viewer) positive is counterclockwise, like the quad's own tilt.
            CHECK(tiltAround(aim * quatFromAxisAngle({0, 0, 1}, 0.5f), dir, a) && nearly(a, 0.5f));
        }
    }
    CHECK(!tiltAround({}, {0, -1, 0}, a));
}

static void quadTilt() {
    const Quat level = quatFromYaw(0.7f) * quatFromAxisAngle({1, 0, 0}, -0.3f);
    CHECK(nearly(tiltOf(level, level), 0));
    CHECK(nearly(tiltOf(level, level * quatFromAxisAngle({0, 0, 1}, -1.1f)), -1.1f));
}

static void smallTurnsDontCount() {
    RollGrab g;
    bool snapped = true;
    g.begin(0);
    for (int i = 0; i <= 10; ++i) CHECK(g.update(true, degToRad(static_cast<float>(i)), snapped) == 0 && !snapped);
}

static void followsTheHandAndSnaps() {
    RollGrab g;
    bool snapped = false;
    g.begin(0);
    float tilt = 0, last = 0;
    int clicks = 0;
    for (int i = 0; i <= 110; ++i) {
        tilt = g.update(true, degToRad(static_cast<float>(i)), snapped);
        CHECK(std::fabs(tilt - last) < degToRad(8));  // no jumps beyond the snap
        last = tilt;
        if (i == 57) CHECK(nearly(tilt, degToRad(45)));  // 12 degrees of slack
        if (snapped) ++clicks;
    }
    CHECK(nearly(tilt, kPi / 2) == false);  // 98 degrees: past the snap
    CHECK(clicks == 1);
}

static void keepsItsTiltWhenMovedAgain() {
    RollGrab g;
    bool snapped = false;
    g.begin(0.5f);
    CHECK(g.update(true, 2.0f, snapped) == 0.5f);
    CHECK(g.update(false, 0, snapped) == 0.5f);
    CHECK(g.update(true, -1.0f, snapped) == 0.5f);  // a gap in tracking isn't a turn
    // Across the +-180 degree seam.
    g.begin(0);
    g.update(true, degToRad(170), snapped);
    g.update(true, degToRad(-175), snapped);  // 15 degrees on
    CHECK(nearly(g.update(true, degToRad(-135), snapped), degToRad(40)));
}

int main() {
    tiltIsMeasuredAroundTheRay();
    quadTilt();
    smallTurnsDontCount();
    followsTheHandAndSnaps();
    keepsItsTiltWhenMovedAgain();
    if (g_failures == 0) std::printf("roll_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
