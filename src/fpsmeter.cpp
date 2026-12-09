#include "fpsmeter.h"

#include <algorithm>
#include <cmath>

namespace pd {

namespace {
// How far off center the counter's middle sits (degrees). Inside both eyes' views on a Crystal Light, clear of
// the lens edges.
constexpr float kCornerYawDeg = 20.0f;
constexpr float kCornerPitchDeg = 15.0f;
constexpr float kDistanceM = 1.0f;
constexpr float kWidthsM[kFpsSizeCount] = {0.09f, 0.12f, 0.16f};  // ~5, 7 and 9 degrees wide at 1 m
}  // namespace

void RateMeter::add(double now, long long frames) {
    if (!m_samples.empty()) {
        // Start over after a gap (the counter was off) too, so the rate isn't an average over the gap.
        if (frames < m_samples.back().second || now - m_samples.back().first > m_window) m_samples.clear();
        else if (now <= m_samples.back().first) return;  // same instant: keep the first sample
    }
    m_samples.emplace_back(now, frames);
    // Keep one sample at or before the window's start so the rate always spans the whole window.
    while (m_samples.size() > 2 && m_samples[1].first <= now - m_window) m_samples.pop_front();
}

std::optional<double> RateMeter::rate() const {
    if (m_samples.size() < 2) return std::nullopt;
    const auto& [t0, f0] = m_samples.front();
    const auto& [t1, f1] = m_samples.back();
    const double dt = t1 - t0;
    if (dt < m_window * 0.2) return std::nullopt;
    return static_cast<double>(f1 - f0) / dt;
}

int fpsTone(double fps, double refreshHz) {
    if (refreshHz <= 0) return 0;
    if (fps >= refreshHz * 0.9) return 0;
    if (fps >= refreshHz * 0.45) return 1;
    return 2;
}

HudPlacement fpsHudPlacement(FpsCorner corner, int size, float aspect) {
    const bool left = corner == FpsCorner::TopLeft || corner == FpsCorner::BottomLeft;
    const bool top = corner == FpsCorner::TopLeft || corner == FpsCorner::TopRight;
    // Parallel to the face, not turned toward the eyes: a quad turned toward an off-center eye ray shows its
    // horizontal edges sloping in perspective, so the plate looks tilted. Facing straight ahead keeps them level.
    HudPlacement p;
    p.pose.orientation = {0, 0, 0, 1};
    p.pose.position = {kDistanceM * std::tan(degToRad(left ? -kCornerYawDeg : kCornerYawDeg)),
                       kDistanceM * std::tan(degToRad(top ? kCornerPitchDeg : -kCornerPitchDeg)), -kDistanceM};
    p.widthM = kWidthsM[std::clamp(size, 0, kFpsSizeCount - 1)];
    p.heightM = p.widthM * aspect;
    return p;
}

}  // namespace pd
