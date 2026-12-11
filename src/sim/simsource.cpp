#include "sim/simsource.h"

#include <windows.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#include "log.h"
#include "sim/lmuconvert.h"
#include "sim/lmudata.h"
#include "sim/lmurest.h"
#include "sim/trackers.h"

namespace pd::sim {

namespace {
constexpr auto kInterval = std::chrono::milliseconds(10);  // the game writes about every 10-20 ms
constexpr auto kIdleInterval = std::chrono::milliseconds(1000);
constexpr double kStaleSeconds = 2.0;    // data not moving: not on track
constexpr double kReleaseSeconds = 30.0; // let go of the mapping (the game may have quit)

std::wstring widenPath(const std::string& utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

std::string readFile(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeFile(const std::wstring& path, const std::string& text) {
    const std::wstring tmp = path + L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out << text;
    }
    MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

double seconds() { return steadySeconds(); }

// The shared memory, while it's open.
class Mapping {
public:
    ~Mapping() { close(); }
    bool open() {
        if (m_view) return true;
        m_handle = OpenFileMappingW(FILE_MAP_READ, FALSE, lmu::kSharedMemoryName);
        if (!m_handle) return false;
        m_view = MapViewOfFile(m_handle, FILE_MAP_READ, 0, 0, sizeof(lmu::ObjectOut));
        if (!m_view) {
            close();
            return false;
        }
        LOG("sim: LMU shared memory opened");
        return true;
    }
    void close() {
        if (m_view) UnmapViewOfFile(m_view);
        if (m_handle) CloseHandle(m_handle);
        if (m_view || m_handle) LOG("sim: LMU shared memory closed");
        m_view = nullptr;
        m_handle = nullptr;
    }
    const lmu::ObjectOut* data() const { return static_cast<const lmu::ObjectOut*>(m_view); }

private:
    HANDLE m_handle = nullptr;
    void* m_view = nullptr;
};
}  // namespace

SimSource::SimSource() {
    m_latest = std::make_shared<Published>();
    m_dir = appDataDir() + L"\\sim";
    CreateDirectoryW(m_dir.c_str(), nullptr);
    CreateDirectoryW((m_dir + L"\\usage").c_str(), nullptr);
    m_thread = std::thread([this] { run(); });
}

SimSource::~SimSource() {
    m_quit = true;
    if (m_thread.joinable()) m_thread.join();
}

void SimSource::setActive(bool active) {
    if (m_active.exchange(active) != active) LOG("sim: reader %s", active ? "active" : "idle");
}

std::shared_ptr<const Published> SimSource::latest() const {
    std::lock_guard lock(m_mutex);
    return m_latest;
}

void SimSource::run() {
    SetThreadDescription(GetCurrentThread(), L"sim reader");
    Mapping mapping;
    auto copy = std::make_unique<lmu::ObjectOut>();
    DeltaTracker delta;
    UsageTracker fuel(false), energy(true);
    std::string combo;
    uint64_t version = 0;
    double lastMoved = 0, lastMovedET = -1, lastElapsed = -1;
    double sampledAt = 0;  // when the player's telemetry clock last moved
    double lastCurrentET = -1;
    int lastSessionType = -1;
    LmuRest rest;
    bool wasOnTrack = false;
    double nextOpenTry = 0;

    while (!m_quit) {
        const double now = seconds();
        if (!m_active) {
            rest.setActive(false);
            if (mapping.data()) mapping.close();
            std::this_thread::sleep_for(kIdleInterval / 4);
            continue;
        }
        if (!mapping.data()) {
            if (now < nextOpenTry || !mapping.open()) {
                if (now >= nextOpenTry) nextOpenTry = now + 1.0;
                auto pub = std::make_shared<Published>();
                pub->snapshot.version = ++version;
                {
                    std::lock_guard lock(m_mutex);
                    m_latest = pub;
                }
                std::this_thread::sleep_for(kIdleInterval / 4);
                continue;
            }
            lastMoved = now;
        }

        // Copy, then use the copy only if the game wasn't midway through an update (TinyPedal's check).
        std::memcpy(copy.get(), mapping.data(), sizeof(lmu::ObjectOut));
        const bool consistent = copy->scoring.scoringInfo.numVehicles == copy->telemetry.activeVehicles;
        auto pub = std::make_shared<Published>();
        Snapshot& s = pub->snapshot;
        s.connected = true;
        if (consistent && convertLmu(*copy, s)) {
            // Moving data: the session clock or the player's telemetry clock advances.
            if (s.player.elapsed != lastElapsed) sampledAt = now;
            if (s.session.currentET != lastMovedET || s.player.elapsed != lastElapsed) {
                lastMoved = now;
                lastMovedET = s.session.currentET;
                lastElapsed = s.player.elapsed;
            }
            const bool fresh = now - lastMoved < kStaleSeconds;
            s.sampledAt = sampledAt;
            s.onTrack = fresh && copy->scoring.scoringInfo.inRealtime != 0 && s.playerIndex >= 0 && s.player.valid;

            if (s.onTrack) {
                // A new session or another car: start the laps over, and load what's known for this combo. The
                // delta compares with the best lap of this session only, so a new session starts without one.
                const std::string key = comboKey(s);
                const bool sessionRestarted = lastCurrentET >= 0 && s.session.currentET < lastCurrentET - 1;
                const bool newSession = key != combo || sessionRestarted || s.session.type != lastSessionType;
                lastSessionType = s.session.type;
                if (newSession || !wasOnTrack) {
                    delta.resetLap();
                    fuel.resetLap();
                    energy.resetLap();
                }
                if (newSession) delta.resetSession();
                if (key != combo) {
                    combo = key;
                    const std::wstring name = widenPath(key);
                    float perLapFuel = 0, perLapEnergy = 0;
                    std::istringstream in(readFile(m_dir + L"\\usage\\" + name + L".txt"));
                    in >> perLapFuel >> perLapEnergy;
                    fuel.setRemembered(perLapFuel > 0 ? perLapFuel : 0);
                    energy.setRemembered(perLapEnergy > 0 ? perLapEnergy : 0);
                    LOG("sim: on track: %s", key.c_str());
                }
                // Damage the shared memory doesn't have, from the game's REST API.
                const RestDamage damage = rest.damage();
                if (damage.valid && now - damage.at < 5) {
                    s.player.aeroDamage = damage.aero;
                    s.player.suspensionDamage = damage.suspension;
                }
                Derived& d = pub->derived;
                if (delta.update(s, d)) LOG("sim: new best lap %.3f s", delta.bestLapTime());
                const Car* me = s.playerCar();
                double planLap = d.estimatedLap > 0 ? d.estimatedLap : d.bestLap;
                if (!(planLap > 0) && me) planLap = me->bestLap > 0 ? me->bestLap : me->estimatedLapTime;
                const bool fuelAdded = fuel.update(s, planLap, d.fuel);
                const bool energyAdded = energy.update(s, planLap, d.energy);
                if (fuelAdded || energyAdded) {
                    char text[64];
                    snprintf(text, sizeof text, "%.4f %.5f\n", fuel.perLap(), energy.perLap());
                    writeFile(m_dir + L"\\usage\\" + widenPath(combo) + L".txt", text);
                }
            }
            rest.setActive(s.onTrack);
            if (s.onTrack != wasOnTrack) LOG("sim: %s", s.onTrack ? "driving" : "not driving");
            wasOnTrack = s.onTrack;
            lastCurrentET = s.session.currentET;
        } else {
            // Mid-update or no session: keep showing the last good data, but not as "on track" once stale.
            auto last = latest();
            pub->snapshot = last->snapshot;
            pub->derived = last->derived;
            pub->snapshot.onTrack = last->snapshot.onTrack && now - lastMoved < kStaleSeconds;
        }
        s.version = ++version;
        {
            std::lock_guard lock(m_mutex);
            m_latest = pub;
        }
        if (now - lastMoved > kReleaseSeconds) {
            mapping.close();  // lets the game's mapping go away if it quit; reopened when it's back
            nextOpenTry = now + 2.0;
        }
        std::this_thread::sleep_for(kInterval);
    }
}

}  // namespace pd::sim
