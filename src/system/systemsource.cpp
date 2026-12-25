#include "system/systemsource.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace pd::sys {

void SystemSource::setHardwareActive(bool on) {
    if (on == m_hardwareActive) return;
    m_hardwareActive = on;
    m_hardware.setActive(on);
    if (!on) {
        // Stale numbers would read as live ones next time: start from unknown.
        m_snapshot.gpu = {};
        m_snapshot.cpu = {};
        m_snapshot.memory = {};
        m_snapshot.power.totalW = -1;  // what was used so far still counts
        m_powerAt = {};
        m_dirty = true;
    }
}

void SystemSource::shutdown() { setHardwareActive(false); }

void SystemSource::addFps(double now, float fps, float refreshHz, bool smoothing, bool smoothingAvailable, bool game) {
    m_history.add(now, fps, smoothing);
    VrStats& vr = m_snapshot.vr;
    vr.fps = fps > 0 ? fps : -1;
    vr.refreshHz = refreshHz;
    vr.smoothing = smoothing;
    vr.smoothingAvailable = smoothingAvailable;
    vr.tone = fps > 0 ? fpsTone(fps, refreshHz) : -1;
    if (vr.game != game) m_history.reset();  // the overlay's own rate isn't part of a game's history
    vr.game = game;
    vr.history = m_history.points();
    m_dirty = true;
}

void SystemSource::setGame(uint32_t pid, const std::wstring& name) {
    m_hardware.setGame(pid, name);
    if (m_snapshot.session.game != name) {
        m_snapshot.session.game = name;
        m_dirty = true;
    }
}

void SystemSource::setHeadset(const HeadsetStats& h) {
    const HeadsetStats& o = m_snapshot.headset;
    if (o.loaded == h.loaded && o.model == h.model && o.refreshHz == h.refreshHz && o.profile == h.profile && o.render == h.render &&
        o.quadViews == h.quadViews && o.centerRendering == h.centerRendering && o.smartSmoothingOn == h.smartSmoothingOn) {
        return;
    }
    m_snapshot.headset = h;
    m_dirty = true;
}

void SystemSource::setSession(double headsetSeconds, double gameSeconds) {
    SessionStats& s = m_snapshot.session;
    // Widgets show whole seconds: only those count as a change.
    if (std::floor(s.headsetSeconds) == std::floor(headsetSeconds) && std::floor(s.gameSeconds) == std::floor(gameSeconds)) return;
    if (headsetSeconds < s.headsetSeconds) m_snapshot.power = {};  // put on again: a new session
    s.headsetSeconds = headsetSeconds;
    s.gameSeconds = gameSeconds;
    m_dirty = true;
}

void SystemSource::update() {
    if (m_hardwareActive) {
        const auto r = m_hardware.latest();
        if (r.version != m_hardwareVersion) {
            m_hardwareVersion = r.version;
            m_snapshot.gpu = r.gpu;
            m_snapshot.cpu = r.cpu;
            m_snapshot.memory = r.memory;
            PowerStats& p = m_snapshot.power;
            const float cpuW = r.cpu.powerW, gpuW = r.gpu.powerW;
            p.totalW = cpuW < 0 && gpuW < 0 ? -1 : std::max(cpuW, 0.0f) + std::max(gpuW, 0.0f);
            p.peakW = std::max(p.peakW, p.totalW);
            const auto at = std::chrono::steady_clock::now();
            if (p.totalW >= 0 && m_powerAt != std::chrono::steady_clock::time_point{}) {
                const double seconds = std::chrono::duration<double>(at - m_powerAt).count();
                p.usedWh += p.totalW * std::min(seconds, 5.0) / 3600;  // a gap (sleep) isn't consumption
            }
            m_powerAt = at;
            m_dirty = true;
        }
    }
    // The Clock widget shows the wall clock's seconds: a new one is a change too.
    const long long second = static_cast<long long>(std::time(nullptr));
    if (second != m_second) {
        m_second = second;
        m_dirty = true;
    }
    if (m_dirty) {
        m_dirty = false;
        ++m_snapshot.version;
    }
}

}  // namespace pd::sys
