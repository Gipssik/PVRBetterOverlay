#include <cmath>
#include <cstdio>

#include "fpsmeter.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static bool near(double a, double b, double eps = 0.01) { return std::fabs(a - b) < eps; }

static void rateFromCounter() {
    RateMeter m(1.0);
    CHECK(!m.rate());
    m.add(10.0, 1000);
    CHECK(!m.rate());
    m.add(10.1, 1009);  // too short a span yet
    CHECK(!m.rate());
    for (int i = 2; i <= 20; ++i) m.add(10.0 + i * 0.1, 1000 + i * 9);  // 90 fps
    CHECK(m.rate() && near(*m.rate(), 90.0));
    // Drops to 45 fps: after a window the old rate is gone.
    double t = 12.0;
    long long f = 1180;
    for (int i = 0; i < 12; ++i) m.add(t += 0.1, f += 4), m.add(t += 0.1, f += 5);
    CHECK(m.rate() && near(*m.rate(), 45.0, 2.6));
}

static void counterRestarts() {
    RateMeter m(1.0);
    for (int i = 0; i <= 10; ++i) m.add(i * 0.1, 5000 + i * 9);
    CHECK(m.rate());
    m.add(1.1, 3);  // a new app's frame index
    CHECK(!m.rate());
    for (int i = 1; i <= 10; ++i) m.add(1.1 + i * 0.1, 3 + i * 12);
    CHECK(m.rate() && near(*m.rate(), 120.0));
}

static void gapStartsOver() {
    RateMeter m(1.0);
    for (int i = 0; i <= 10; ++i) m.add(i * 0.1, i * 9);  // 90 fps
    m.add(60.0, 2000);  // a minute later: no average over the pause
    CHECK(!m.rate());
    m.add(60.5, 2030);
    CHECK(m.rate() && near(*m.rate(), 60.0));
}

static void sameInstantIgnored() {
    RateMeter m(1.0);
    m.add(1.0, 0);
    m.add(1.0, 50);
    m.add(1.5, 45);  // not backwards against the kept sample (0)
    CHECK(m.rate() && near(*m.rate(), 90.0));
}

static void tones() {
    CHECK(fpsTone(90, 90) == 0);
    CHECK(fpsTone(82, 90) == 0);
    CHECK(fpsTone(79, 90) == 1);
    CHECK(fpsTone(45, 90) == 1);
    CHECK(fpsTone(30, 90) == 2);
    CHECK(fpsTone(12, 0) == 0);  // unknown refresh rate
}

static void placement() {
    const float aspect = 0.5f;
    for (int c = 0; c < kFpsCornerCount; ++c) {
        const auto corner = static_cast<FpsCorner>(c);
        const HudPlacement p = fpsHudPlacement(corner, 1, aspect);
        const bool left = corner == FpsCorner::TopLeft || corner == FpsCorner::BottomLeft;
        const bool top = corner == FpsCorner::TopLeft || corner == FpsCorner::TopRight;
        CHECK((p.pose.position.x < 0) == left);
        CHECK((p.pose.position.y > 0) == top);
        CHECK(near(p.pose.position.z, -1.0, 1e-6));
        // Parallel to the face (edges level in the view): no rotation.
        const Vec3 normal = rotate(p.pose.orientation, {0, 0, 1});
        CHECK(near(normal.z, 1.0, 1e-6));
        CHECK(near(p.heightM, p.widthM * aspect, 1e-6));
    }
    const float small = fpsHudPlacement(FpsCorner::TopLeft, 0, aspect).widthM;
    const float medium = fpsHudPlacement(FpsCorner::TopLeft, 1, aspect).widthM;
    const float large = fpsHudPlacement(FpsCorner::TopLeft, 2, aspect).widthM;
    CHECK(small < medium && medium < large);
    CHECK(fpsHudPlacement(FpsCorner::TopLeft, 9, aspect).widthM == large);  // clamped
}

int main() {
    rateFromCounter();
    counterRestarts();
    gapStartsOver();
    sameInstantIgnored();
    tones();
    placement();
    if (g_failures == 0) std::printf("fpsmeter_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
