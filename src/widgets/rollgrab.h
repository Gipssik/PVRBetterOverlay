#pragma once

// Turning a widget by turning the wrist while holding it. The widget keeps facing you; this is its tilt around
// the line of sight. Small wrist movements don't count (moving a widget around always turns the hand a bit), and
// it snaps when it's nearly level or upright, so it's easy to get straight again.

#include <cmath>

#include "vrmath.h"

namespace pd::widgets {

inline float wrapAngle(float a) { return std::remainder(a, 2 * kPi); }

// How far `q` is tilted around `dir` (a unit vector) from upright; positive turns counterclockwise as seen by
// someone looking along `dir`. False when looking nearly straight up or down, where upright means nothing.
inline bool tiltAround(Quat q, Vec3 dir, float& angle) {
    if (std::fabs(dir.y) > 0.97f) return false;
    const auto flat = [&](Vec3 v) { return v - dir * dot(v, dir); };
    const Vec3 ref = flat({0, 1, 0}), up = flat(rotate(q, {0, 1, 0}));
    if (length(up) < 0.1f) return false;
    angle = std::atan2(-dot(cross(ref, up), dir), dot(ref, up));
    return true;
}

// The tilt around its own normal of a quad oriented `world`, compared with `level`.
inline float tiltOf(Quat level, Quat world) {
    const Quat d = conjugate(level) * world;
    return wrapAngle(2 * std::atan2(d.z, d.w));
}

class RollGrab {
public:
    static constexpr float kDeadzone = 12 * kPi / 180;
    static constexpr float kSnap = 6 * kPi / 180;

    // widgetTilt: the widget's tilt when it was grabbed.
    void begin(float widgetTilt) { *this = {}, m_base = m_tilt = widgetTilt; }

    // The hand's tilt this frame (valid = it could be told). Returns the widget's tilt. snapped: it just clicked
    // into place.
    float update(bool valid, float handTilt, bool& snapped) {
        snapped = false;
        if (!valid) {
            m_havePrev = false;
            return m_tilt;
        }
        if (m_havePrev) m_turned += wrapAngle(handTilt - m_prev);
        m_prev = handTilt;
        m_havePrev = true;
        if (!m_turning) {
            if (std::fabs(m_turned) < kDeadzone) return m_tilt;
            m_turning = true;
            m_turned = 0;  // start from here, without a jump
        }
        float tilt = wrapAngle(m_base + m_turned);
        const float quarter = std::round(tilt / (kPi / 2)) * (kPi / 2);
        const bool snap = std::fabs(tilt - quarter) < kSnap;
        if (snap) tilt = quarter;
        snapped = snap && !m_snapped;
        m_snapped = snap;
        return m_tilt = wrapAngle(tilt);
    }

private:
    float m_base = 0, m_tilt = 0, m_prev = 0, m_turned = 0;
    bool m_havePrev = false, m_turning = false, m_snapped = true;  // no click for the place it starts in
};

}  // namespace pd::widgets
