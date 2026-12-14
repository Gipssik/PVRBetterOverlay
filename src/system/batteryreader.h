#pragma once

// Follows Pimax Play's log for the controller batteries shown next to the toolbar clock (see pimaxplay.h for
// why the runtime is never asked). A thread of its own looks at the file every few seconds while the toolbar
// is on screen and reads only what was appended since. If the log hasn't been written for a while (Pimax Play
// isn't running) the batteries are unknown.

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "system/pimaxplay.h"

namespace pd::sys {

class BatteryReader {
public:
    BatteryReader() = default;
    ~BatteryReader();
    BatteryReader(const BatteryReader&) = delete;
    BatteryReader& operator=(const BatteryReader&) = delete;

    void setActive(bool on);
    ControllerBatteries latest() const;

private:
    void run();
    void poll();

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::thread m_thread;
    bool m_stop = false;
    ControllerBatteries m_latest;

    // The reading thread's own state.
    std::wstring m_path;
    unsigned long long m_fileId = 0;
    long long m_offset = -1;  // read up to here; -1 = not opened yet
    long long m_size = -1;
    std::optional<std::chrono::steady_clock::time_point> m_grewAt;  // when the file last grew
    std::string m_tail;       // an incomplete block carried over to the next read
    ControllerBatteries m_known;
};

}  // namespace pd::sys
