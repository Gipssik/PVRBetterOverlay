#include "layout.h"

#include <algorithm>

namespace pd {

std::vector<QuadPlacement> computeLayout(const std::vector<MonitorRect>& monitors, const LayoutParams& params) {
    std::vector<QuadPlacement> out;
    if (monitors.empty()) {
        return out;
    }

    const MonitorRect* primary = &monitors.front();
    for (const auto& m : monitors) {
        if (m.primary) {
            primary = &m;
            break;
        }
    }

    const float metersPerPixel = params.primaryWidthM / static_cast<float>(std::max(1L, primary->width()));
    const float originX = (primary->left + primary->right) * 0.5f;
    const float originY = (primary->top + primary->bottom) * 0.5f;
    const float radius = std::max(0.1f, params.distanceM);

    out.reserve(monitors.size());
    for (const auto& m : monitors) {
        const float leftM = (m.left - originX) * metersPerPixel;
        const float rightM = (m.right - originX) * metersPerPixel;
        // Desktop Y grows downwards, VR Y grows upwards.
        const float centerYM = -((m.top + m.bottom) * 0.5f - originY) * metersPerPixel + params.verticalOffsetM;

        QuadPlacement q;
        q.widthM = m.width() * metersPerPixel;
        q.heightM = m.height() * metersPerPixel;

        if (!params.curved) {
            q.pose.position = {(leftM + rightM) * 0.5f, centerYM, -radius};
        } else {
            // Treat horizontal desktop distance as arc length around the viewer, then place each
            // (flat) screen as the chord between its edge angles. Neighbouring screens share edge
            // angles, so their edges touch exactly instead of overlapping or leaving gaps.
            const float thetaLeft = leftM / radius;
            const float thetaRight = rightM / radius;
            const float thetaCenter = (thetaLeft + thetaRight) * 0.5f;
            const float halfSpan = std::min((thetaRight - thetaLeft) * 0.5f, 1.4f);  // keep < 90 deg
            const float chordScale = halfSpan > 1e-4f ? std::sin(halfSpan) / halfSpan : 1.0f;
            const float chordDistance = radius * std::cos(halfSpan);

            q.pose.position = {chordDistance * std::sin(thetaCenter), centerYM, -chordDistance * std::cos(thetaCenter)};
            q.pose.orientation = quatFromYaw(-thetaCenter);  // face back towards the viewer
            // Chord is slightly shorter than the arc; shrink height too so the aspect ratio stays exact.
            q.widthM *= chordScale;
            q.heightM *= chordScale;
        }
        out.push_back(q);
    }
    return out;
}

}  // namespace pd
