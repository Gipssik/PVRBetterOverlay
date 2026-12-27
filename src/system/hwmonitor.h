#pragma once

// PC hardware for the System widgets, sampled once a second on a thread of its own while a widget needs it:
//   CPU      load per logical processor, effective clock and (Windows 11) package power, all from Windows
//            performance counters, like Task Manager. Temperature, and power where Windows has none, from a
//            monitoring program if one is running (see cpusensors.h).
//   memory   RAM in use, and the game's private memory
//   GPU      the headset's GPU. NVIDIA: NVML (nvml.dll, part of the driver) for load, VRAM, temperature, clock,
//            power and fan. Others: VRAM from the performance counters; load from pi_server (set by the overlay).
// Nothing here needs administrator rights.

#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

#include "system/sysdata.h"

namespace pd::sys {

class HardwareMonitor {
public:
    HardwareMonitor() = default;
    ~HardwareMonitor();
    HardwareMonitor(const HardwareMonitor&) = delete;
    HardwareMonitor& operator=(const HardwareMonitor&) = delete;

    // The headset's GPU (from the runtime), before setActive.
    void setAdapter(LUID luid, const std::wstring& name, uint64_t dedicatedBytes, uint32_t vendorId);
    // The sampling thread runs while active.
    void setActive(bool on);
    void setGame(uint32_t pid, const std::wstring& name);
    // pi_server's measure of GPU load (percent), used when NVML has none.
    void setRuntimeGpuLoad(float percent);

    struct Result {
        uint64_t version = 0;
        GpuStats gpu;
        CpuStats cpu;
        MemoryStats memory;
    };
    Result latest() const;

    struct Impl;

private:
    void run();

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::thread m_thread;
    bool m_stop = false;
    Result m_result;
    // Inputs (under m_mutex).
    LUID m_luid{};
    std::wstring m_adapterName;
    uint64_t m_dedicated = 0;
    uint32_t m_vendor = 0;
    uint32_t m_gamePid = 0;
    std::wstring m_gameName;
    float m_runtimeGpuLoad = -1;
};

}  // namespace pd::sys
