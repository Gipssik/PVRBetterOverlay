#include "windowmatch.h"

#include <algorithm>
#include <cmath>

namespace pd {

std::vector<int> matchWindows(const std::vector<WindowKey>& saved, const std::vector<WindowKey>& open,
                              const std::vector<bool>& taken) {
    std::vector<int> out(saved.size(), -1);
    std::vector<bool> used(open.size(), false);
    for (size_t i = 0; i < open.size() && i < taken.size(); ++i) used[i] = taken[i];
    auto sameApp = [](const WindowKey& a, const WindowKey& b) { return a.exe == b.exe && a.cls == b.cls; };

    // Exact matches first, so a window that is clearly some entry's isn't handed to another one by the loose rule.
    for (size_t s = 0; s < saved.size(); ++s) {
        for (size_t o = 0; o < open.size(); ++o) {
            if (used[o] || !sameApp(saved[s], open[o]) || saved[s].title != open[o].title) continue;
            out[s] = static_cast<int>(o);
            used[o] = true;
            break;
        }
    }
    for (size_t s = 0; s < saved.size(); ++s) {
        if (out[s] >= 0 || saved[s].panel) continue;
        int only = -1, count = 0;
        for (size_t o = 0; o < open.size(); ++o) {
            if (used[o] || open[o].panel || !sameApp(saved[s], open[o])) continue;
            only = static_cast<int>(o);
            ++count;
        }
        // Two entries of the same app competing for one window: the first takes it.
        if (count == 1) {
            out[s] = only;
            used[only] = true;
        }
    }
    return out;
}

namespace {
// Slides a span of `width` from `start` outwards (dir = +1 right, -1 left) past every taken span it touches.
float firstFit(float start, int dir, float width, float gap, std::vector<AngleSpan> taken) {
    // Near edge of the candidate, then its far edge.
    float nearEdge = start;
    for (bool moved = true; moved;) {
        moved = false;
        const float lo = dir > 0 ? nearEdge : nearEdge - width;
        const float hi = dir > 0 ? nearEdge + width : nearEdge;
        for (const auto& t : taken) {
            if (t.hi + gap <= lo || t.lo - gap >= hi) continue;
            nearEdge = dir > 0 ? t.hi + gap : t.lo - gap;
            moved = true;
            break;
        }
    }
    return nearEdge + dir * width * 0.5f;
}
}  // namespace

float placeBeside(const AngleSpan& screens, float width, float gap, const std::vector<AngleSpan>& taken) {
    width = std::max(width, 0.0f);
    const float right = firstFit(screens.hi + gap, +1, width, gap, taken);
    const float left = firstFit(screens.lo - gap, -1, width, gap, taken);
    return std::fabs(left) < std::fabs(right) ? left : right;
}

}  // namespace pd
