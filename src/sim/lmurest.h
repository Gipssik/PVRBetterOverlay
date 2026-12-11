#pragma once

// Le Mans Ultimate's local REST API (the game's own UI server, http://localhost:6397), for what the shared
// memory doesn't have: aero and suspension damage, from the repair screen's data
// (/rest/garage/UIScreen/RepairAndRefuel: wearables.body.aero, wearables.suspension[4], 0 = intact .. 1 =
// destroyed), as TinyPedal reads them. Polled once a second on its own thread while active, so a slow or
// missing server never holds up the shared memory reader.

#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace pd::sim {

struct RestDamage {
    bool valid = false;
    float aero = -1;
    std::array<float, 4> suspension{-1, -1, -1, -1};  // FL, FR, RL, RR
    double at = 0;  // steadySeconds() of the answer
};

// Reads the repair screen's JSON. False if it isn't that.
bool parseRepairAndRefuel(const std::string& json, RestDamage& out);

class LmuRest {
public:
    LmuRest();
    ~LmuRest();
    void setActive(bool active) { m_active = active; }
    RestDamage damage() const;

private:
    void run();

    std::thread m_thread;
    std::atomic<bool> m_quit{false};
    std::atomic<bool> m_active{false};
    mutable std::mutex m_mutex;
    RestDamage m_damage;
};

}  // namespace pd::sim
