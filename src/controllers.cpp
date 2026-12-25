#include "controllers.h"

#include <algorithm>
#include <cmath>

namespace pd {

namespace {
// Index squeeze force, 0..1: resting fingers stay near 0.
constexpr float kForcePress = 0.5f;
constexpr float kForceRelease = 0.25f;
// Vive trackpad: a press inside this radius is a stick click, outside it a stick push.
constexpr float kPadCenterRadius = 0.4f;
// A press that started in the center becomes a push once the thumb is clearly off it (the position can also lag
// the click by a moment and read as the center).
constexpr float kPadLeaveRadius = 0.55f;
// While the trigger or grip holds something, only pushes mean anything: nearly the whole pad is for them.
constexpr float kPadHoldingRadius = 0.15f;
constexpr float kPadMinPush = 0.7f;  // pressing is deliberate: never a push too weak to notice
}  // namespace

const char* controllerKindName(ControllerKind kind) {
    switch (kind) {
        case ControllerKind::Crystal: return "Crystal";
        case ControllerKind::Index: return "Index";
        case ControllerKind::Vive: return "Vive";
        case ControllerKind::Unknown: break;
    }
    return "unknown";
}

ControllerKind controllerKindFromType(std::string_view type) {
    if (type == "pimax_crystal") return ControllerKind::Crystal;
    if (type == "knuckles") return ControllerKind::Index;
    if (type == "vive_controller") return ControllerKind::Vive;
    return ControllerKind::Unknown;
}

ControllerKind controllerKindFromSetting(std::string_view value) {
    if (value == "crystal") return ControllerKind::Crystal;
    if (value == "index") return ControllerKind::Index;
    if (value == "vive") return ControllerKind::Vive;
    return ControllerKind::Unknown;
}

bool usesLighthouse(ControllerKind forced, int trackingStyle) {
    return forced == ControllerKind::Index || forced == ControllerKind::Vive || trackingStyle == kTrackingStyleLighthouse;
}

Pose controllerRayOffset(ControllerKind kind, int hand) {
    // The aim poses PimaxXR (the open-source Pimax OpenXR runtime) uses for these controllers, relative to the
    // same hand pose. Given for the left hand; the right one is mirrored.
    const float side = hand == 0 ? 1.0f : -1.0f;
    const Vec3 forward{0, 0, -0.05f};
    switch (kind) {
        case ControllerKind::Index:
            return {quatFromYaw(degToRad(-15.0f * side)) * quatFromAxisAngle({1, 0, 0}, degToRad(-40.0f)), forward};
        case ControllerKind::Vive: return {quatFromAxisAngle({1, 0, 0}, degToRad(5.0f)), forward};
        case ControllerKind::Crystal:
        case ControllerKind::Unknown: break;
    }
    return {};  // straight along the hand pose
}

HandInput ControllerAdapter::adapt(ControllerKind kind, const HandInput& raw) {
    HandInput out = raw;
    if (kind == ControllerKind::Index) {
        m_gripped = raw.gripForce > (m_gripped ? kForceRelease : kForcePress);
        out.grip = m_gripped ? 1.0f : 0.0f;
        // The runtime's own grip button may come from the capacitive value too.
        out.buttons = m_gripped ? raw.buttons | button::kGrip : raw.buttons & ~button::kGrip;
    } else {
        m_gripped = false;
    }

    if (kind == ControllerKind::Vive) {
        if (raw.buttons & button::kMenu) out.buttons |= button::kB;
        // A push that slides over the center stays a push.
        const bool holding = raw.trigger > 0.5f || (raw.buttons & button::kGrip) != 0;
        if (!(raw.buttons & button::kTouchPad)) {
            m_pad = Pad::Up;
        } else if (m_pad != Pad::Edge) {
            const float radius = holding ? kPadHoldingRadius : m_pad == Pad::Up ? kPadCenterRadius : kPadLeaveRadius;
            m_pad = std::hypot(raw.padX, raw.padY) < radius ? Pad::Center : Pad::Edge;
        }
        out.buttons &= ~button::kStick;
        if (m_pad == Pad::Center) out.buttons |= button::kStick;
        out.stickX = out.stickY = 0;
        if (m_pad == Pad::Edge) {
            // One direction at a time, like a D-pad: pressing the bottom only shrinks, it doesn't also pull closer.
            const bool sideways = std::fabs(raw.padX) > std::fabs(raw.padY);
            const float push = sideways ? raw.padX : raw.padY;
            (sideways ? out.stickX : out.stickY) = std::copysign(std::max(std::fabs(push), kPadMinPush), push);
        }
    } else {
        m_pad = Pad::Up;
    }
    return out;
}

}  // namespace pd
