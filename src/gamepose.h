#pragma once

// Where a game's cockpit is in the tracking space, so widgets can stay in it. Pure: unit tested.
//
// A seated game puts the driver's eyes at the origin of its seated space. Until the game recenters by itself
// that is the runtime's tracking origin, and a runtime recenter (holding Home) moves that origin for the game
// and for us alike, so the cockpit's pose here doesn't change. When the game recenters by itself, its space
// moves inside the runtime's one, and nothing tells other programs: we do the same math on the same button.

#include <cmath>

#include "vrmath.h"

namespace pd {

// How the game recenters by itself.
enum class GameRecenterMath {
    Standard,       // the seated origin goes to the head: its position and heading
    OpenComposite,  // OpenVR games on OpenXR (Le Mans Ultimate): BaseSystem::ResetSeatedZeroPose, see below
};

// The rotation around +Y in `q` (its twist), radians.
inline float twistYawOf(Quat q) { return 2 * std::atan2(q.y, q.w); }

// The cockpit's pose after the game recentered with the head at `head`, given the pose before.
inline Pose gamePoseAfterRecenter(const Pose& before, const Pose& head, GameRecenterMath math) {
    const Pose local = compose(inverse(before), head);
    const Quat turned = quatFromYaw(twistYawOf(before.orientation) + twistYawOf(local.orientation));
    // OpenComposite turns the head's offset by the new heading, where the old one is right, so its origin
    // misses the head unless you look straight ahead. Pressing again closes in on it. The widgets have to
    // miss by the same amount to stay with the cockpit.
    const Quat offsetTurn = math == GameRecenterMath::OpenComposite ? turned : before.orientation;
    return {turned, before.position + rotate(offsetTurn, local.position)};
}

}  // namespace pd
