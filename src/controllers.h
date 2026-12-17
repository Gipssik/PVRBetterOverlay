#pragma once

// Which controllers are in the hands, and how they differ from Pimax's own.
//
// The overlay reads poses and buttons from the Pimax runtime, whatever tracks them. With Lighthouse tracking
// (base stations) the runtime passes on Valve Index controllers or HTC Vive wands, and those differ from the
// Crystal controllers the rest of the overlay is written for:
//
//   Index  "Grip" is the capacitive squeeze value: it is high while the controller is just held. Taken as a
//          grip it would turn every trigger pull into a window grab and the stick into a resize, so the grip
//          is the squeeze force here.
//          The hand pose points well above where the controller points.
//   Vive   No stick and no B button: the trackpad and the menu button stand in for them.
//
// adapt() turns a hand's raw input into what a Crystal controller would report, so nothing else has to care.

#include <cstdint>
#include <string_view>

#include "vrmath.h"

namespace pd {

enum class ControllerKind { Unknown, Crystal, Index, Vive };

const char* controllerKindName(ControllerKind kind);

// From the runtime's ControllerType property ("pimax_crystal", "knuckles", "vive_controller").
ControllerKind controllerKindFromType(std::string_view type);
// From the controller_type setting: crystal, index or vive; anything else (auto) is Unknown.
ControllerKind controllerKindFromSetting(std::string_view value);

// From the runtime's hand pose to where the laser starts and points (-Z). hand: 0 = left, 1 = right.
Pose controllerRayOffset(ControllerKind kind, int hand);

struct HandInput {
    uint32_t buttons = 0;  // pvrButton bits
    float trigger = 0;
    float grip = 0;
    float gripForce = 0;
    float stickX = 0, stickY = 0;
    float padX = 0, padY = 0;
};

// pvrButton bits (PVR_Types.h), repeated here so this file needs no Pimax headers; input.cpp checks they match.
namespace button {
constexpr uint32_t kMenu = 0x02, kGrip = 0x08, kTouchPad = 0x10, kStick = 0x20, kB = 0x80;
}

// One per hand: keeps what's needed between frames.
class ControllerAdapter {
public:
    HandInput adapt(ControllerKind kind, const HandInput& raw);

private:
    enum class Pad { Up, Center, Edge };
    bool m_gripped = false;
    Pad m_pad = Pad::Up;
};

}  // namespace pd
