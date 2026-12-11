#pragma once

// Reads Le Mans Ultimate's shared memory on a background thread (about 100 times a second), keeps the delta
// and fuel trackers going, and publishes snapshots for the widgets. Fuel figures are kept per
// track and class in %LOCALAPPDATA%\PVRBetterOverlay\sim. Aero and suspension damage come from the game's
// REST API (LmuRest).
//
// Opening the mapping read-only never creates it: the game makes it when it starts. While the data stops
// moving (game paused, quit, menus) the snapshot reports !onTrack, and the mapping is let go after a while.

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "sim/simdata.h"

namespace pd::sim {

struct Published {
    Snapshot snapshot;
    Derived derived;
};

class SimSource {
public:
    SimSource();
    ~SimSource();
    SimSource(const SimSource&) = delete;
    SimSource& operator=(const SimSource&) = delete;

    // Starts / stops the reader thread (only runs while something wants the data).
    void setActive(bool active);

    // The latest snapshot (never null).
    std::shared_ptr<const Published> latest() const;

private:
    void run();

    std::atomic<bool> m_active{false};
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
    mutable std::mutex m_mutex;
    std::shared_ptr<const Published> m_latest;
    std::wstring m_dir;
};

}  // namespace pd::sim
