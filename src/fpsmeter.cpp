#include "fpsmeter.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace pd {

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

void FpsHistory::add(double now, float fps, bool smoothing) {
    if (!std::isfinite(fps)) fps = 0;
    if (!m_points.empty()) {
        if (now < m_points.back().t) m_points.clear();
        else if (now == m_points.back().t) m_points.pop_back();
    }
    m_points.push_back({now, fps, smoothing});
    while (!m_points.empty() && m_points.front().t < now - m_keep) m_points.pop_front();
}

FpsSummary FpsHistory::summary(double now, double windowSeconds, double refreshHz) const {
    constexpr double kMaxSpan = 1.0;  // a reading stands for at most this long (sampling paused)
    struct Span {
        float fps;
        double dt;
    };
    std::vector<Span> spans;
    FpsSummary s;
    double weighted = 0, full = 0, smooth = 0;
    const double from = now - windowSeconds;
    for (size_t i = 0; i < m_points.size(); ++i) {
        const FpsPoint& p = m_points[i];
        const double end = i + 1 < m_points.size() ? m_points[i + 1].t : now;
        const double start = std::max(p.t, from);
        const double dt = std::min(end, p.t + kMaxSpan) - start;
        if (p.fps <= 0 || dt <= 0) continue;
        spans.push_back({p.fps, dt});
        s.seconds += dt;
        weighted += p.fps * dt;
        if (fpsTone(p.fps, refreshHz) == 0) full += dt;
        if (p.smoothing) smooth += dt;
    }
    if (spans.empty() || s.seconds <= 0) return s;
    s.valid = true;
    s.average = static_cast<float>(weighted / s.seconds);
    s.fullRate = static_cast<float>(full / s.seconds);
    s.smoothing = static_cast<float>(smooth / s.seconds);
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.fps < b.fps; });
    s.minimum = spans.front().fps;
    // The 1% low: walk up from the slowest until 1% of the time is covered.
    double covered = 0;
    s.low1 = spans.front().fps;
    for (const Span& sp : spans) {
        covered += sp.dt;
        s.low1 = sp.fps;
        if (covered >= s.seconds * 0.01) break;
    }
    return s;
}

}  // namespace pd
