#pragma once

// Frame rate arithmetic for the System widgets, kept free of Windows and PVR so it can be unit tested:
// frame counters -> frames per second, the counter's color, and the last minute of frame rates behind the
// frame time graph and the stability numbers.

#include <deque>
#include <optional>
#include <utility>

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

// One frame rate reading.
struct FpsPoint {
    double t = 0;          // seconds
    float fps = 0;         // <= 0: unknown (a gap in the graph)
    bool smoothing = false;  // Smart Smoothing was running
};

// What the last stretch of readings adds up to.
struct FpsSummary {
    bool valid = false;
    float average = 0;     // time-weighted
    float low1 = 0;        // the 1% low: 99% of the time was at or above this
    float minimum = 0;
    float fullRate = 0;    // share of the time (0..1) at the headset's refresh rate (green)
    float smoothing = 0;   // share of the time Smart Smoothing ran
    double seconds = 0;    // how much time the readings cover
};

// The frame rate over the last `keepSeconds`, one reading at a time (a few per second).
class FpsHistory {
public:
    explicit FpsHistory(double keepSeconds = 60) : m_keep(keepSeconds) {}

    // A reading that goes back in time starts over; one at the same instant replaces the last.
    void add(double now, float fps, bool smoothing);
    void reset() { m_points.clear(); }
    const std::deque<FpsPoint>& points() const { return m_points; }

    // Over the readings of the last `windowSeconds` before `now`. Each reading counts for the time until the
    // next one (the last until `now`, at most a second). Unknown readings don't count.
    FpsSummary summary(double now, double windowSeconds, double refreshHz) const;

private:
    double m_keep;
    std::deque<FpsPoint> m_points;
};

}  // namespace pd
