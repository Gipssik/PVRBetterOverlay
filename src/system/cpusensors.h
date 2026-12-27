#pragma once

// CPU temperature and power from a monitoring program that's running. Windows lets no ordinary program read the
// temperature (it takes a kernel driver, and the overlay installs none), but these share what they read:
//   MSI Afterburner         shared memory, if CPU temperature / CPU power are ticked in its monitoring settings
//   Core Temp               shared memory, always
//   Libre Hardware Monitor  its web server, if Options > Remote web server is on
// This part only parses, so it can be unit tested; hwmonitor.cpp does the reading.

#include <cstddef>
#include <string_view>

namespace pd::sys {

struct CpuSensors {
    float tempC = -1;
    float powerW = -1;
};

inline constexpr const wchar_t* kAfterburnerMapping = L"MAHMSharedMemory";
inline constexpr const wchar_t* kCoreTempMapping = L"CoreTempMappingObjectEx";
inline constexpr int kLibreHardwareMonitorPort = 8085;

// `data` is a copy of the whole shared memory. Anything unexpected gives unknown (-1) values.
CpuSensors parseAfterburner(const void* data, size_t size);
CpuSensors parseCoreTemp(const void* data, size_t size);
CpuSensors parseLibreHardwareMonitor(std::string_view json);  // its /data.json

}  // namespace pd::sys
