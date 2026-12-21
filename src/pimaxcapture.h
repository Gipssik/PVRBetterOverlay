#pragma once

// Pimax Play's capture settings on disk, and Pimax Play's own captures.
//
// The settings (see capturesettings.h) are read from and written to %APPDATA%\PimaxClient\config.json, so
// Settings > Recording and Pimax Play's Capture page show the same values. A write changes only the one key's
// value in the file (the rest stays byte for byte) and replaces the file atomically, the way Play's own store
// writes it. Play reads that file on every access, but its open Capture page keeps what it loaded until it is
// opened again.
//
// Recordings, instant replay and screenshots started from Pimax Play (or its hotkeys) run PimaxToolkit too,
// which records Pimax's undistorted mirror: that mirror misplaces quad layers (see the capture rule in
// overlay.h). CaptureWatch notices them, so the overlay draws into its eye buffer meanwhile.

#include <windows.h>

#include <atomic>
#include <string>
#include <string_view>
#include <thread>

#include "capturesettings.h"

namespace pd {

// Reads Play's settings over the defaults (missing or unknown values keep them) and fills in the default
// folders. False if Play's settings file isn't there (then `out` has Play's defaults).
bool loadCaptureSettings(CaptureSettings& out);

// Writes one of Play's keys (`rawValue` is JSON: jsonString(...), "30", "true"). False if the file is missing or
// can't be written.
bool saveCaptureSetting(std::string_view key, const std::string& rawValue);

// Creates a folder and its parents. False if it doesn't exist afterwards.
bool ensureFolder(const std::wstring& path);

// Watches for PimaxToolkit processes capturing the mirror (the overlay's own included): checks twice a second on
// a thread of its own (listing processes and reading command lines takes a few milliseconds).
class CaptureWatch {
public:
    ~CaptureWatch() { stop(); }
    void start();
    void stop();
    bool active() const { return m_active; }

private:
    void run();

    std::thread m_thread;
    HANDLE m_wake = nullptr;
    std::atomic<bool> m_stop = false;
    std::atomic<bool> m_active = false;
};

}  // namespace pd
