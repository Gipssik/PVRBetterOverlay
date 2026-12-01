#pragma once

// Records what you see in the headset by driving Pimax's own recorder, PimaxToolkit.exe (the same tool
// and command line Pimax Play's capture feature uses):
//   start: PimaxToolkit record undistorted --output-dir <dir> --eye RIGHT --fps N --bitrate NM --json-status
//   stop:  PimaxToolkit record stop   (the recording process then finalizes the MP4 and exits)
// System audio and the microphone come from the Windows default devices unless disabled.
// Analytics upload is always turned off (--no-analytics).

#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace pd {

struct RecorderOptions {
    int fps = 60;
    int bitrateMbps = 30;
    bool systemAudio = true;
    bool microphone = true;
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
    std::wstring outputDir() const;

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

// Crops the right eye out of a side-by-side undistorted mirror frame (PNG) and saves it as PNG.
bool cropRightEye(const std::wstring& source, const std::wstring& target);

// One-shot screenshots through the same tool: PimaxToolkit mirror undistorted <temp> 1 dumps one
// side-by-side frame, then cropRightEye saves the right eye to Pictures\PVRBetterOverlay. (This toolkit build has
// no "screenshot" command even though Pimax Play's code calls one.)
class Screenshotter {
public:
    ~Screenshotter();
    bool busy() const { return m_busy; }
    void capture();
    // GetTickCount64() of the last finished capture (0 = none) and whether it failed.
    uint64_t lastFinishedAt(bool* failed = nullptr) const;

private:
    std::atomic<bool> m_busy = false;
    std::atomic<uint64_t> m_finishedAt = 0;
    std::atomic<bool> m_failed = false;
    std::thread m_thread;
};

}  // namespace pd
