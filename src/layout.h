#pragma once

// Maps the Windows monitor arrangement to screen placements in front of the viewer.
//
// All monitors share one meters-per-pixel scale, so relative sizes and positions match Windows'
// Display Settings exactly. The primary monitor is centered straight ahead; scaling the group
// changes primaryWidthM and everything else follows.

#include <vector>

#include "vrmath.h"

namespace pd {

struct MonitorRect {
    long left = 0, top = 0, right = 0, bottom = 0;  // virtual-desktop pixels, like RECT
    bool primary = false;

    long width() const { return right - left; }
    long height() const { return bottom - top; }
    bool operator==(const MonitorRect&) const = default;
};

struct LayoutParams {
    float primaryWidthM = 1.5f;     // physical width of the primary screen in VR
    float distanceM = 1.4f;         // flat: viewer to the screens. curved: radius the screen edges sit on
                                    // (screen centers end up slightly closer)
    float verticalOffsetM = -0.1f;  // primary screen center relative to eye height
    bool curved = true;             // wrap screens around the viewer instead of one flat wall
};

struct QuadPlacement {
    Pose pose;  // in viewer-anchor space: origin at the eyes, -Z forward, quad faces +Z
    float widthM = 0;
    float heightM = 0;
};

// One placement per monitor, in the same order as `monitors`.
std::vector<QuadPlacement> computeLayout(const std::vector<MonitorRect>& monitors, const LayoutParams& params);

}  // namespace pd
