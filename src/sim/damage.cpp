#include "sim/damage.h"

#include <algorithm>
#include <cmath>

namespace pd::sim {

namespace {
const wchar_t* const kWheelNames[4] = {L"FL", L"FR", L"RL", L"RR"};

std::wstring percent(float v) { return std::to_wstring(std::lround(std::clamp(v, 0.0f, 1.0f) * 100)) + L"%"; }

float dentSeverity(int dent) { return dent >= 2 ? 0.8f : dent == 1 ? 0.3f : 0.0f; }

// The three parts of the front or the rear: one item at the worst (the middle one if it's as bad as any).
void addEnd(std::vector<DamageItem>& out, const Player& p, int left, const wchar_t* end, const wchar_t* tip) {
    const int middle = left + 1;
    int worst = middle, hit = 0;
    for (int zone = left; zone < left + 3; ++zone) {
        if (bodyDent(p, zone) > 0) ++hit;
        if (bodyDent(p, zone) > bodyDent(p, worst)) worst = zone;
    }
    if (hit == 0) return;
    std::wstring name = end;
    if (hit == 1 && worst != middle) name += worst == left ? L" LEFT" : L" RIGHT";
    out.push_back({DamageKind::Body, worst, dentSeverity(bodyDent(p, worst)), L"BODY", name, tip});
}
}  // namespace

int bodyDent(const Player& p, int zone) {
    // Where the game keeps each part in its list (TinyPedal's mapping).
    static constexpr int kIndex[kBodyZones] = {1, 0, 7, 2, 6, 3, 4, 5};
    return zone < 0 || zone >= kBodyZones ? 0 : std::clamp(p.dents[kIndex[zone]], 0, 2);
}

float bodyDamage(const Player& p) {
    int sum = 0;
    for (int zone = 0; zone < kBodyZones; ++zone) sum += bodyDent(p, zone);
    return std::min(1.0f, sum / 16.0f + (p.partDetached ? 0.25f : 0.0f));
}

bool damageKnown(const Player& p) {
    return p.aeroDamage >= 0 && std::all_of(p.suspensionDamage.begin(), p.suspensionDamage.end(), [](float v) { return v >= 0; });
}

std::vector<DamageItem> damageItems(const Player& p) {
    std::vector<DamageItem> out;
    if (p.aeroDamage > kDamageSeen) {
        out.push_back({DamageKind::Aero, 0, p.aeroDamage, L"AERO", percent(p.aeroDamage), L"Less downforce, more drag"});
    }
    addEnd(out, p, kFrontLeft, L"FRONT", L"Less front grip, understeer");
    for (int i = 0; i < 4; ++i) {
        const bool front = i < 2, right = i % 2 == 1;
        const std::wstring wheel = kWheelNames[i];
        if (i == 2) {
            for (const int zone : {kLeft, kRight}) {
                if (const int dent = bodyDent(p, zone)) {
                    out.push_back({DamageKind::Body, zone, dentSeverity(dent), L"BODY", zone == kLeft ? L"LEFT SIDE" : L"RIGHT SIDE",
                                   L"More drag, lower top speed"});
                }
            }
        }
        if (p.wheels[i].detached) {
            // Nothing else about this corner matters any more.
            out.push_back({DamageKind::WheelOff, i, 1.0f, L"WHEEL OFF", wheel,
                           front ? L"Barely steers, crawl to the pits" : L"Barely drives, crawl to the pits"});
            continue;
        }
        if (p.suspensionDamage[i] > kDamageSeen) {
            // The outer wheel carries the car: a bent front right hurts in left turns.
            const wchar_t* tip = !front ? L"Less traction, rear steps out"
                                 : right ? L"Pulls aside, less grip in lefts"
                                         : L"Pulls aside, less grip in rights";
            out.push_back({DamageKind::Suspension, i, p.suspensionDamage[i], L"SUSPENSION", wheel + L" " + percent(p.suspensionDamage[i]), tip});
        }
        if (p.wheels[i].flat) {
            out.push_back({DamageKind::Puncture, i, 0.7f, L"PUNCTURE", wheel,
                           right ? L"Pulls right, very little grip" : L"Pulls left, very little grip"});
        }
    }
    addEnd(out, p, kRearLeft, L"REAR", L"Less rear downforce");
    if (p.partDetached) out.push_back({DamageKind::WingOff, 0, 0.9f, L"AERO", L"REAR WING OFF", L"Unstable in fast corners"});
    return out;
}

}  // namespace pd::sim
