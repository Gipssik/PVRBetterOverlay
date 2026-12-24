#include <cmath>
#include <cstdio>

#include "controllers.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static bool nearly(float a, float b) { return std::fabs(a - b) < 1e-3f; }

static void recognizesTypes() {
    CHECK(controllerKindFromType("pimax_crystal") == ControllerKind::Crystal);
    CHECK(controllerKindFromType("knuckles") == ControllerKind::Index);
    CHECK(controllerKindFromType("vive_controller") == ControllerKind::Vive);
    CHECK(controllerKindFromType("") == ControllerKind::Unknown);
    CHECK(controllerKindFromSetting("index") == ControllerKind::Index);
    CHECK(controllerKindFromSetting("auto") == ControllerKind::Unknown);
}

static void tellsLighthouseFromInsideOut() {
    constexpr int kImu = 1, kInsideOut = 3;
    CHECK(usesLighthouse(ControllerKind::Unknown, kTrackingStyleLighthouse));
    // Not known (yet), or no base stations: as before Lighthouse support.
    for (const int style : {-1, 0, kImu, kInsideOut}) {
        CHECK(!usesLighthouse(ControllerKind::Unknown, style));
        CHECK(!usesLighthouse(ControllerKind::Crystal, style));
        CHECK(usesLighthouse(ControllerKind::Index, style));
        CHECK(usesLighthouse(ControllerKind::Vive, style));
    }
    // controller_type = crystal changes the buttons, not what tracks the headset.
    CHECK(usesLighthouse(ControllerKind::Crystal, kTrackingStyleLighthouse));
}

static void crystalAndUnknownAreUntouched() {
    for (const auto kind : {ControllerKind::Crystal, ControllerKind::Unknown}) {
        ControllerAdapter a;
        const HandInput raw{button::kMenu | button::kGrip | button::kTouchPad, 0.5f, 0.8f, 0.1f, 0.2f, -0.3f, 0.9f, 0.9f};
        const HandInput out = a.adapt(kind, raw);
        CHECK(out.buttons == raw.buttons && out.grip == raw.grip && out.trigger == raw.trigger);
        CHECK(out.stickX == raw.stickX && out.stickY == raw.stickY);
        for (int h = 0; h < 2; ++h) {
            const Vec3 d = rotate(controllerRayOffset(kind, h).orientation, {0, 0, -1});
            CHECK(nearly(d.x, 0) && nearly(d.y, 0) && nearly(d.z, -1));
            CHECK(length(controllerRayOffset(kind, h).position) == 0);
        }
    }
}

static void holdingAnIndexControllerIsNotAGrip() {
    ControllerAdapter a;
    HandInput raw;
    raw.grip = 1.0f;  // fingers around it
    raw.buttons = button::kGrip;
    raw.trigger = 1.0f;
    HandInput out = a.adapt(ControllerKind::Index, raw);
    CHECK(out.grip == 0 && (out.buttons & button::kGrip) == 0);
    CHECK(out.trigger == 1.0f);

    raw.gripForce = 0.7f;  // squeezed
    out = a.adapt(ControllerKind::Index, raw);
    CHECK(out.grip == 1.0f && (out.buttons & button::kGrip) != 0);
    raw.gripForce = 0.3f;  // eased off: still holding a window
    CHECK(a.adapt(ControllerKind::Index, raw).grip == 1.0f);
    raw.gripForce = 0.1f;
    CHECK(a.adapt(ControllerKind::Index, raw).grip == 0);
    raw.gripForce = 0.3f;
    CHECK(a.adapt(ControllerKind::Index, raw).grip == 0);
}

static void indexRayPointsDownAndInward() {
    const Vec3 l = rotate(controllerRayOffset(ControllerKind::Index, 0).orientation, {0, 0, -1});
    const Vec3 r = rotate(controllerRayOffset(ControllerKind::Index, 1).orientation, {0, 0, -1});
    CHECK(nearly(l.y, -std::sin(degToRad(40))) && nearly(r.y, l.y));
    CHECK(l.x > 0.1f && nearly(r.x, -l.x));
    CHECK(l.z < 0 && nearly(r.z, l.z));
}

static void viveMenuIsRightClickAndPadIsStick() {
    ControllerAdapter a;
    HandInput raw;
    raw.buttons = button::kMenu;
    CHECK((a.adapt(ControllerKind::Vive, raw).buttons & button::kB) != 0);

    raw = {};
    raw.padY = 0.9f;  // only touching: a resting thumb doesn't scroll
    CHECK(a.adapt(ControllerKind::Vive, raw).stickY == 0);
    raw.buttons = button::kTouchPad;
    HandInput out = a.adapt(ControllerKind::Vive, raw);
    CHECK(out.stickY == 0.9f && (out.buttons & button::kStick) == 0);
    raw.padY = 0.1f;  // slides over the center: still a push
    CHECK((a.adapt(ControllerKind::Vive, raw).buttons & button::kStick) == 0);

    raw.buttons = 0;
    a.adapt(ControllerKind::Vive, raw);
    raw.buttons = button::kTouchPad;  // pressed in the center
    out = a.adapt(ControllerKind::Vive, raw);
    CHECK((out.buttons & button::kStick) != 0 && out.stickY == 0);
}

static void vivePadWhileHolding() {
    ControllerAdapter a;
    HandInput raw;
    raw.trigger = 1;  // holding a widget
    raw.buttons = button::kTouchPad;
    raw.padX = 0.2f;
    raw.padY = -0.3f;  // the bottom, but not far out: still shrinks, and only that
    HandInput out = a.adapt(ControllerKind::Vive, raw);
    CHECK(out.stickY == -0.7f && out.stickX == 0 && (out.buttons & button::kStick) == 0);
    raw.padX = 0.9f;
    out = a.adapt(ControllerKind::Vive, raw);
    CHECK(out.stickX == 0.9f && out.stickY == 0);

    // The click arrives before the position does.
    ControllerAdapter b;
    raw = {};
    raw.trigger = 1;
    raw.buttons = button::kTouchPad;
    CHECK(b.adapt(ControllerKind::Vive, raw).stickY == 0);
    raw.padY = -0.8f;
    out = b.adapt(ControllerKind::Vive, raw);
    CHECK(out.stickY == -0.8f && (out.buttons & button::kStick) == 0);

    // Holding nothing, the center is still a click, also when the thumb rolls a little.
    ControllerAdapter c;
    raw = {};
    raw.buttons = button::kTouchPad;
    raw.padY = -0.3f;
    CHECK((c.adapt(ControllerKind::Vive, raw).buttons & button::kStick) != 0);
    raw.padY = -0.5f;
    CHECK((c.adapt(ControllerKind::Vive, raw).buttons & button::kStick) != 0);
}

int main() {
    recognizesTypes();
    tellsLighthouseFromInsideOut();
    crystalAndUnknownAreUntouched();
    holdingAnIndexControllerIsNotAGrip();
    indexRayPointsDownAndInward();
    viveMenuIsRightClickAndPadIsStick();
    vivePadWhileHolding();
    if (g_failures == 0) std::printf("controllers_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
