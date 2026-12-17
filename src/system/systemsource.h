#pragma once

// Gathers what the System widgets show into one Snapshot: the frame rate and Pimax settings the overlay's
// frame loop reads from the runtime, the hardware the HardwareMonitor thread samples, and the session times.

#include <windows.h>

#include <chrono>
#include <string>

#include "fpsmeter.h"
#include "system/hwmonitor.h"
#include "system/sysdata.h"

namespace pd::sys {

class SystemSource {
public:
    void setAdapter(LUID luid, const std::wstring& name, uint64_t dedicatedBytes, uint32_t vendorId) {
        m_hardware.setAdapter(luid, name, dedicatedBytes, vendorId);
    }
    // Hardware is sampled only while a widget shows it.
    void setHardwareActive(bool on);
    void shutdown();

    // One frame rate reading (a few a second). fps <= 0: unknown.
    void addFps(double now, float fps, float refreshHz, bool smoothing, bool smoothingAvailable, bool game);
    void setRuntimeGpuLoad(float percent) { m_hardware.setRuntimeGpuLoad(percent); }
    void setGame(uint32_t pid, const std::wstring& name);
    void setHeadset(const HeadsetStats& headset);
    void setSession(double headsetSeconds, double gameSeconds);

    // Brings in the hardware thread's latest numbers; call once a frame before reading the snapshot.
    void update();
    const Snapshot& snapshot() const { return m_snapshot; }

private:
    HardwareMonitor m_hardware;
    bool m_hardwareActive = false;
    uint64_t m_hardwareVersion = 0;
    FpsHistory m_history{60};
    Snapshot m_snapshot;
    bool m_dirty = true;
    long long m_second = 0;
    std::chrono::steady_clock::time_point m_powerAt{};  // of the last reading counted into usedWh
};

}  // namespace pd::sys
