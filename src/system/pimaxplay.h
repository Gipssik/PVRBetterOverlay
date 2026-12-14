#pragma once

// Controller batteries as Pimax Play logs them.
//
// Asking the runtime (pvr_getTrackedDeviceIntProperty(..., BatteryPercent_int)) stalls pi_server's tracking
// for seconds on every call, so the overlay never does. Pimax Play gets the same values from its own channel
// and writes a block to its log (%APPDATA%\PimaxClient\logs\main.log) whenever any of them changes:
//
//   [2026-11-27 20:13:04.716] [info]  [device-pump] HMDData Changed:  {
//     ...
//     HMD_control0_status: 2,
//     HMD_control0_tracking_status: 3,
//     HMD_control0_battery_percent: 62,
//     ...
//     HMD_control1_status: 0,
//     HMD_control1_battery_percent: 0,
//     ...
//   }
//
// status: 0 off, 1 on (not tracked yet), 2 on and tracked; the battery is valid whenever it isn't 0.
//
// Reading that file is all the overlay does: nothing reaches the runtime.

#include <string_view>

namespace pd::sys {

struct ControllerBattery {
    bool connected = false;
    int percent = -1;  // 0..100, -1 unknown
};

struct ControllerBatteries {
    bool found = false;  // a complete block was in the text
    ControllerBattery hands[2];  // 0 left, 1 right (Pimax's control0 / control1)
};

// The last complete "HMDData Changed" block in a piece of Pimax Play's log.
ControllerBatteries lastControllerBatteries(std::string_view text);

}  // namespace pd::sys
