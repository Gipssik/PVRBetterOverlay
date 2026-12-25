#include <cmath>
#include <cstdio>

#include "gamepose.h"
#include "layout.h"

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
static bool near(Vec3 a, Vec3 b, float eps = 1e-4f) { return length(a - b) <= eps; }

// World-space point on a placed quad; u,v in [-0.5, 0.5], v up.
static Vec3 quadPoint(const QuadPlacement& q, float u, float v) {
    return q.pose.position + rotate(q.pose.orientation, {u * q.widthM, v * q.heightM, 0});
}

static void singlePrimaryIsCenteredAhead() {
    LayoutParams p{1.5f, 1.4f, -0.1f, false};
    auto out = computeLayout({{0, 0, 2560, 1440, true}}, p);
    CHECK(out.size() == 1);
    CHECK(near(out[0].pose.position, {0, -0.1f, -1.4f}));
    CHECK(near(out[0].widthM, 1.5f));
    CHECK(near(out[0].heightM, 1.5f * 1440 / 2560));
}

static void flatSideBySideKeepsWindowsArrangement() {
    LayoutParams p{2.0f, 1.0f, 0.0f, false};
    // Secondary 1920x1080 to the right of a 2560x1440 primary, top-aligned like Windows often does.
    auto out = computeLayout({{0, 0, 2560, 1440, true}, {2560, 0, 4480, 1080, false}}, p);
    const float mpp = 2.0f / 2560;
    CHECK(near(out[1].widthM, 1920 * mpp));
    CHECK(near(out[1].pose.position.x, (2560 / 2.0f + 1920 / 2.0f) * mpp));
    // Top edges align: primary top = +720px, secondary top = same.
    CHECK(near(out[0].pose.position.y + out[0].heightM / 2, out[1].pose.position.y + out[1].heightM / 2));
}

static void primaryNotFirstStillCentered() {
    LayoutParams p{1.5f, 1.4f, 0.0f, true};
    auto out = computeLayout({{-1920, 0, 0, 1080, false}, {0, 0, 2560, 1440, true}}, p);
    CHECK(near(out[1].pose.position.x, 0));
    CHECK(out[0].pose.position.x < 0);
}

static void curvedNeighboursShareEdges() {
    LayoutParams p{1.5f, 1.2f, 0.0f, true};
    auto out = computeLayout({{0, 0, 2560, 1440, true}, {2560, 0, 5120, 1440, false}, {-2560, 0, 0, 1440, false}}, p);
    CHECK(near(quadPoint(out[0], 0.5f, 0), quadPoint(out[1], -0.5f, 0)));
    CHECK(near(quadPoint(out[2], 0.5f, 0), quadPoint(out[0], -0.5f, 0)));
    // Every screen faces the viewer: its normal points back at the origin horizontally.
    for (const auto& q : out) {
        Vec3 normal = rotate(q.pose.orientation, {0, 0, 1});
        Vec3 toViewer = Vec3{0, 0, 0} - Vec3{q.pose.position.x, 0, q.pose.position.z};
        CHECK(near(dot(normal, toViewer * (1.0f / length(toViewer))), 1.0f));
    }
    // Same-size screens are mirror images around the primary.
    CHECK(near(out[1].pose.position.x, -out[2].pose.position.x));
    CHECK(near(out[1].pose.position.z, out[2].pose.position.z));
}

static void monitorAboveIsHigher() {
    LayoutParams p{1.5f, 1.4f, 0.0f, true};
    auto out = computeLayout({{0, 0, 2560, 1440, true}, {0, -1440, 2560, 0, false}}, p);
    CHECK(out[1].pose.position.y > out[0].pose.position.y);
    CHECK(near(out[1].pose.position.x, 0));
}

static void scalingIsUniform() {
    LayoutParams small{1.0f, 1.4f, 0.0f, false};
    LayoutParams big{2.0f, 1.4f, 0.0f, false};
    std::vector<MonitorRect> m{{0, 0, 2560, 1440, true}, {2560, 200, 4480, 1280, false}};
    auto a = computeLayout(m, small);
    auto b = computeLayout(m, big);
    CHECK(near(b[1].widthM, 2 * a[1].widthM));
    CHECK(near(b[1].pose.position.x, 2 * a[1].pose.position.x));
    CHECK(near(b[1].pose.position.y, 2 * a[1].pose.position.y));
}

static void projectionMapsFovEdgesToNdc() {
    // Asymmetric FOV, like a canted/offset headset eye.
    const float L = 1.2f, R = 0.8f, U = 1.0f, D = 1.1f;
    auto ndc = [&](Vec3 p) {
        Clip c = projectToClip(p, L, R, U, D);
        return Vec3{c.x / c.w, c.y / c.w, c.z / c.w};
    };
    const float z = -2.0f;
    CHECK(near(ndc({-L * 2, 0, z}).x, -1));  // left edge
    CHECK(near(ndc({R * 2, 0, z}).x, 1));    // right edge
    CHECK(near(ndc({0, U * 2, z}).y, 1));    // top edge
    CHECK(near(ndc({0, -D * 2, z}).y, -1));  // bottom edge
    CHECK(near(ndc({0, 0, z}).z, 0.5f));
    CHECK(projectToClip({0, 0, 1}, L, R, U, D).w < 0);  // behind the eye
}

static void rotationAndYaw() {
    const Quat q = quatFromYaw(0.5f);
    CHECK(near(yawOf(q), 0.5f));
    // Positive yaw turns forward (-Z) towards -X.
    CHECK(rotate(q, {0, 0, -1}).x < 0);
    const Pose parent{quatFromYaw(kPi / 2), {1, 0, 0}};
    const Pose child = compose(parent, {Quat{}, {0, 0, -1}});
    CHECK(near(child.position, {0, 0, 0}));
}

static void gameRecenter() {
    const Pose first{quatFromYaw(0.2f) * quatFromAxisAngle({1, 0, 0}, -0.3f), {0.3f, -0.2f, 0.1f}};
    const Pose second{quatFromYaw(-0.1f), {0.1f, -0.25f, -0.2f}};
    // Standard: the cockpit goes to the head, upright, wherever it was.
    Pose p = gamePoseAfterRecenter({}, first, GameRecenterMath::Standard);
    CHECK(near(p.position, first.position) && near(yawOf(p.orientation), 0.2f, 1e-3f));
    p = gamePoseAfterRecenter(p, second, GameRecenterMath::Standard);
    CHECK(near(p.position, second.position) && near(yawOf(p.orientation), -0.1f, 1e-3f));
    // OpenComposite: the heading is right, the position misses by the turn of the offset...
    p = gamePoseAfterRecenter({}, first, GameRecenterMath::OpenComposite);
    CHECK(near(p.position, rotate(quatFromYaw(0.2f), first.position)) && near(yawOf(p.orientation), 0.2f, 1e-3f));
    CHECK(length(p.position - first.position) > 0.05f);
    // ...and a second press with the head still gets there.
    p = gamePoseAfterRecenter(p, first, GameRecenterMath::OpenComposite);
    CHECK(near(p.position, first.position, 1e-3f) && near(yawOf(p.orientation), 0.2f, 1e-3f));
}

int main() {
    gameRecenter();
    projectionMapsFovEdgesToNdc();
    rotationAndYaw();
    singlePrimaryIsCenteredAhead();
    flatSideBySideKeepsWindowsArrangement();
    primaryNotFirstStillCentered();
    curvedNeighboursShareEdges();
    monitorAboveIsHigher();
    scalingIsUniform();
    if (g_failures == 0) {
        std::printf("layout_test: all passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
