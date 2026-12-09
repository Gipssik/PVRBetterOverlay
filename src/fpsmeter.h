#pragma once

// The FPS counter's arithmetic, kept free of Windows and PVR so it can be unit tested:
// frame counters -> frames per second, the counter's color, and where its head-locked quad sits.

#include <deque>
#include <optional>
#include <utility>

#include "vrmath.h"

namespace pd {

// Frames per second from samples of an ever-increasing frame counter, over a sliding window.
class RateMeter {
public:
    explicit RateMeter(double windowSeconds = 1.0) : m_window(windowSeconds) {}

    // A counter that goes backwards (another app, a restarted runtime) or a gap longer than the window
    // (sampling paused) starts over.
    void add(double now, long long frames);
    void reset() { m_samples.clear(); }
    // Nothing until the samples span at least a fifth of the window.
    std::optional<double> rate() const;

private:
    double m_window;
    std::deque<std::pair<double, long long>> m_samples;
};

// The counter's color: 0 good (near the headset's refresh rate), 1 warning (around half, where Smart
// Smoothing takes over), 2 bad. Refresh <= 0 (unknown) counts as good.
int fpsTone(double fps, double refreshHz);

enum class FpsCorner { TopLeft = 0, TopRight = 1, BottomLeft = 2, BottomRight = 3 };
inline constexpr int kFpsCornerCount = 4;
inline constexpr int kFpsSizeCount = 3;  // small, medium, large

struct HudPlacement {
    Pose pose;  // relative to the head (a head-locked layer)
    float widthM = 0, heightM = 0;
};

// The counter's quad in a corner of the view: a fixed angle off center, parallel to the face.
// `aspect` is the canvas height / width; `size` is 0 small .. 2 large.
HudPlacement fpsHudPlacement(FpsCorner corner, int size, float aspect);

}  // namespace pd
