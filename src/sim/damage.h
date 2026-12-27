#pragma once

// What's broken on the player's car, as a list a widget can label: which part, how bad, and what it does to the
// car. Works from the snapshot alone. Pure data, unit tested.

#include <string>
#include <vector>

#include "sim/simdata.h"

namespace pd::sim {

// The body parts as drawn, clockwise by row from the front left.
enum BodyZone { kFrontLeft, kFront, kFrontRight, kLeft, kRight, kRearLeft, kRear, kRearRight, kBodyZones };

// Below this a damage fraction counts as intact (it would read 0%).
inline constexpr float kDamageSeen = 0.005f;

enum class DamageKind { Aero, Body, Suspension, Puncture, WheelOff, WingOff };

struct DamageItem {
    DamageKind kind = DamageKind::Body;
    int where = 0;         // a BodyZone for Body, a wheel (FL, FR, RL, RR) for Suspension / Puncture / WheelOff
    float severity = 0;    // 0..1, to rank them
    std::wstring label;    // "SUSPENSION"
    std::wstring name;     // "FR 82%"
    std::wstring tip;      // what it does to the car: general car physics, the game doesn't tell
};

// Dent of a body part: 0 none, 1 some, 2 heavy.
int bodyDent(const Player& p, int zone);
// The dents and a lost part as one fraction (our own estimate, the game only has the dents).
float bodyDamage(const Player& p);
// Everything damaged, front to rear. Dents at the front are one item, placed at the worst of them; same at the rear.
std::vector<DamageItem> damageItems(const Player& p);
// Aero and suspension damage come from the game's REST API; false while it hasn't told all of them.
bool damageKnown(const Player& p);

}  // namespace pd::sim
