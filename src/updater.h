#pragma once

// Updates from GitHub Releases (github.com/Gipssik/PVRBetterOverlay), notify-only: the overlay checks
// in the background and Settings > Updates offers "Update now".
//
// A release carries pi_overlay.exe and pi_overlay.exe.sha256 next to the zip. Installing downloads the
// exe, checks its SHA-256 and version info, renames the running exe aside (allowed while it runs),
// moves the new one in and exits; pi_server starts the new version a few seconds later. If the new
// version keeps failing to start, the next start rolls back to the previous exe.
//
// Only release installs update themselves: install.ps1 puts the exe in %LOCALAPPDATA%\PVRBetterOverlay\app
// with a PVRBetterOverlay.release marker, and Pimax's Runtime\pi_overlay.exe is a symlink to it. Developer
// builds (bin\ of a checkout) and old installs copied into Pimax's folder only check.

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pd {

struct UpdateStatus {
    enum class State { Idle, Checking, UpToDate, Available, Downloading, Installing, Error };
    State state = State::Idle;
    std::string latest;               // newest release version, e.g. "0.2.0" (Available and later)
    std::vector<std::wstring> notes;  // its release notes as plain lines (the Updates tab scrolls them)
    std::wstring error;
    int progress = 0;                 // percent while downloading
    std::wstring checkedAt;           // local time of the last successful check, "14:02"
    bool hasExeAsset = false;         // the release can be installed in place
};

class Updater {
public:
    static constexpr const char* kRepo = "Gipssik/PVRBetterOverlay";

    Updater();
    ~Updater();

    // Run first thing at startup (overlay mode). Cleans up after an update, or rolls back one that keeps
    // failing. Returns false if this process should exit right away (it rolled back; pi_server restarts
    // the previous version).
    static bool startup();
    // Called once this version has run fine for a while: the previous exe isn't needed any more.
    void confirmStartup();

    // Automatic checks: shortly after start, then every few hours (only while `autoCheck`).
    void tick(double now, bool autoCheck);
    void checkNow();
    void install();

    UpdateStatus status() const;
    bool canInstall() const { return m_canInstall; }
    const std::wstring& installNote() const { return m_installNote; }  // why it can't, when it can't
    bool restartRequested() const { return m_restart; }
    std::wstring releasePage() const;

    // --check-update: one synchronous check, logged. --update-now (install = true) also installs it.
    static int runCheck(bool install = false);

private:
    void startWorker(void (Updater::*job)());
    void doCheck();
    void doInstall();
    void setState(UpdateStatus::State state, const std::wstring& error = {});

    mutable std::mutex m_mutex;
    UpdateStatus m_status;
    std::wstring m_exeUrl, m_shaUrl;

    std::thread m_worker;
    std::atomic<bool> m_busy{false};
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_restart{false};

    bool m_canInstall = false;
    std::wstring m_installNote;
    std::wstring m_exePath, m_dir;  // resolved (symlinks followed)
    double m_nextCheck = -1;
};

}  // namespace pd
