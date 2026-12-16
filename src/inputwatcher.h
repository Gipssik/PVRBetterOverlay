#pragma once

// Watches the keyboard, wheels / button boxes / joysticks and Xbox-style controllers for shortcuts, whichever
// window is in front (a game, usually). Nothing is taken away from the game: keys arrive through Raw Input as a
// sink, devices are read through DirectInput in background, non-exclusive mode (a game holding the wheel
// exclusively for force feedback doesn't stop that) and XInput.
//
// It runs on a thread of its own and reports presses only (no releases, no key repeat); the overlay drains them
// once a frame and decides what they do. Keys the overlay types itself (the virtual keyboard) are left out.

#include <windows.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include "inputcode.h"

namespace pd {

class InputWatcher {
public:
    InputWatcher() = default;
    ~InputWatcher();
    InputWatcher(const InputWatcher&) = delete;
    InputWatcher& operator=(const InputWatcher&) = delete;

    void start();
    void stop();

    // What to watch: nothing is read (and no keys go through us) while nothing needs it.
    void setWanted(bool keyboard, bool devices);

    // Presses since the last call, oldest first.
    std::vector<InputCode> drain();

    // A wheel / joystick with this DirectInput instance is plugged in.
    bool connected(const GUID& instance) const;

private:
    void run();

    std::thread m_thread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_wantKeyboard{false}, m_wantDevices{false};
    mutable std::mutex m_mutex;
    std::vector<InputCode> m_pressed;
    std::vector<GUID> m_connected;  // under m_mutex
};

}  // namespace pd
