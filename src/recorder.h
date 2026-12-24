#pragma once

// Records what you see in the headset by driving Pimax's own recorder, PimaxToolkit.exe, with the same command
// line and settings as Pimax Play's Capture page (capturesettings.h):
//   start: PimaxToolkit record undistorted --output-dir <dir> --eye right --video-aspect 16:9 --fps 60
//          --bitrate 20000k [--width W --height H] [--no-mic] [--watermark 1] --json-status
//   stop:  PimaxToolkit record stop   (the recording process then finalizes the MP4 and exits)
// System audio and the microphone come from the Windows default devices.
// Analytics upload is always turned off (--no-analytics).

#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "capturesettings.h"

namespace pd {

struct RecorderOptions {
    CaptureSettings capture;  // Pimax Play's settings, folders filled in (loadCaptureSettings)
    bool silent = false;      // no audio at all (test recordings)
};

class Recorder {
public:
    enum class State { Idle, Starting, Recording, Stopping };

    ~Recorder();

    void start(const RecorderOptions& options);
    void stop();

    State state() const;
    int elapsedSeconds() const;
    std::wstring lastSavedFile() const;
    // Wall-clock tick (GetTickCount64) of the last finished recording; 0 if none. `failed` tells how it ended.
    uint64_t lastFinishedAt(bool* failed = nullptr) const;

private:
    void readerThread(HANDLE process, HANDLE stdoutRead);
    void handleLine(const std::string& line);
    void finish(bool failed);

    mutable std::mutex m_mutex;
    State m_state = State::Idle;
    int m_elapsedMs = 0;
    std::wstring m_currentFile;
    std::wstring m_lastSaved;
    uint64_t m_finishedAt = 0;
    bool m_lastFailed = false;
    bool m_sawStopped = false;
    HANDLE m_process = nullptr;
    std::thread m_reader;
    std::thread m_stopper;
};

// Saves one eye ("left", "right") or both ("both") of a side-by-side undistorted mirror frame (PNG) as PNG, or
// as JPEG when `jpeg`.
bool cropEye(const std::wstring& source, const std::wstring& target, const std::wstring& eye, bool jpeg);

// One-shot screenshots through the same tool: PimaxToolkit mirror undistorted <temp> 1 dumps one
// side-by-side frame, then cropEye saves the eye, format and folder Pimax Play's settings say. (This toolkit
// build has no "screenshot" command even though Pimax Play's code calls one.)
class Screenshotter {
public:
    ~Screenshotter();
    bool busy() const { return m_busy; }
    // `settings` as loadCaptureSettings fills them (the screenshot folder included).
    void capture(const CaptureSettings& settings);
    std::wstring lastSavedFile() const;
    // GetTickCount64() of the last finished capture (0 = none) and whether it failed.
    uint64_t lastFinishedAt(bool* failed = nullptr) const;

private:
    std::atomic<bool> m_busy = false;
    std::atomic<uint64_t> m_finishedAt = 0;
    std::atomic<bool> m_failed = false;
    mutable std::mutex m_mutex;
    std::wstring m_lastSaved;
    std::thread m_thread;
};

}  // namespace pd
