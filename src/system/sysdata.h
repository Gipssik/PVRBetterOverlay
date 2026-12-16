#pragma once

// What the System widgets show: frame rate, PC hardware, the headset's Pimax settings and how long you've been
// in. Filled by SystemSource (the overlay's frame loop and a sampling thread); widgets only read it.
// Values that aren't known are negative (or empty).

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "fpsmeter.h"

namespace pd::sys {

struct VrStats {
    float fps = -1;            // the game in front (pi_server's client_fps), or the overlay itself with no game
    float refreshHz = 0;
    bool smoothing = false;    // Smart Smoothing is running now
    bool smoothingAvailable = false;
    int tone = -1;             // fpsTone: 0 good, 1 warning, 2 bad
    bool game = false;         // a game is in front (else the readings are the overlay's own)
    std::deque<FpsPoint> history;  // the last minute, a few readings a second
};

struct GpuStats {
    std::wstring name;
    float load = -1;          // percent
    float vramUsedGb = -1, vramTotalGb = -1;
    float tempC = -1;
    int clockMhz = -1;
    float powerW = -1, powerLimitW = -1;
    int fanPercent = -1;
};

struct CpuStats {
    std::wstring name;
    float load = -1;          // percent, all cores
    std::vector<float> cores; // percent per logical processor
    int clockMhz = -1;        // effective clock (what Task Manager shows as speed)
    float tempC = -1;         // only with a monitoring program running (cpusensors.h)
    float powerW = -1;        // the whole package
};

// What the CPU and the graphics card draw together. The rest of the PC (board, drives, fans, the power supply's
// own losses) can't be measured from software.
struct PowerStats {
    float totalW = -1;        // of those that are known
    float peakW = -1;
    double usedWh = 0;        // energy since the headset was put on, while a widget needed the readings
};

struct MemoryStats {
    float usedGb = -1, totalGb = -1;
    float gameGb = -1;        // the game's private memory
    std::wstring gameName;
};

// Pimax's settings for the headset (the global ones, or the active Pimax EVO profile).
struct HeadsetStats {
    bool loaded = false;
    std::wstring model;
    float refreshHz = 0;
    std::wstring profile;     // Pimax EVO profile, empty without EVO
    std::wstring render;      // "Auto" / "120%"
    std::wstring quadViews;   // "Off" / preset name
    std::wstring centerRendering;
    bool smartSmoothingOn = false;  // the setting (VrStats::smoothing says whether it runs now)
};

struct SessionStats {
    double headsetSeconds = -1;  // since the headset was last put on (woke from idle)
    double gameSeconds = -1;     // since the game in front came to the front
    std::wstring game;
};

struct Snapshot {
    uint64_t version = 0;        // changes whenever anything here does
    VrStats vr;
    GpuStats gpu;
    CpuStats cpu;
    PowerStats power;
    MemoryStats memory;
    HeadsetStats headset;
    SessionStats session;
};

// Sample values for previews and for arranging widgets in the Widgets sheet without a headset.
void makeDemo(double now, Snapshot& out);

}  // namespace pd::sys
