#include "sim/trackers.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace pd::sim {

namespace {
constexpr double kMinSampleSpacing = 10.0;  // meters between recorded samples
constexpr double kTeleport = 200.0;         // a jump this far in one step: reset / tow, not driving
constexpr double kValidateAfter = 1.0;      // seconds after the line before trusting the game's lap time
constexpr double kValidateWindow = 8.0;
constexpr int kUsageLaps = 3;               // green laps averaged for the per-lap figure
}  // namespace

// ---- Delta -----------------------------------------------------------------------------------------------

void DeltaTracker::resetLap() {
    m_current.clear();
    m_recording = false;
    m_lapValid = true;
    m_lastLaps = -1;
    m_lastDist = -1;
    m_estDist = 0;
    m_lastElapsed = -1;
    m_pending.clear();
    m_pendingSince = -1;
    m_delta = 0;
    m_trendTime = -1;
    m_trend = 0;
}

void DeltaTracker::resetSession() {
    resetLap();
    clearBest();
    m_sessionBest = 0;
    m_lastLap = 0;
    m_lastLapValid = true;
    m_lastLapSeen = 0;
}

void DeltaTracker::setBest(std::vector<Sample> samples, double lapTime) {
    m_best = std::move(samples);
    m_bestTime = lapTime > 0 && m_best.size() >= 10 ? lapTime : 0;
    if (m_bestTime <= 0) m_best.clear();
}

double DeltaTracker::timeAt(const std::vector<Sample>& samples, double distance) {
    if (samples.size() < 2) return -1;
    if (distance <= samples.front().distance) return samples.front().time;
    if (distance >= samples.back().distance) return samples.back().time;
    const auto it = std::lower_bound(samples.begin(), samples.end(), distance,
                                     [](const Sample& s, double d) { return s.distance < d; });
    const Sample& b = *it;
    const Sample& a = *(it - 1);
    const double span = b.distance - a.distance;
    const double t = span > 1e-6 ? (distance - a.distance) / span : 0;
    return a.time + (b.time - a.time) * t;
}

bool DeltaTracker::update(const Snapshot& s, Derived& out) {
    bool newBest = false;
    const Car* me = s.playerCar();
    if (!me || !s.player.valid) return false;
    const Player& p = s.player;
    const double elapsed = p.elapsed;
    const double lapTime = p.currentLapTime;

    // Scoring positions come a few times a second; carry the distance forward with the speed in between.
    if (me->lapDist != m_lastDist) {
        m_estDist = me->lapDist;
        if (m_lastDist >= 0 && std::fabs(me->lapDist - m_lastDist) > kTeleport &&
            me->totalLaps == m_lastLaps) {
            m_recording = false;  // moved without driving there
            m_current.clear();
        }
        m_lastDist = me->lapDist;
    } else if (m_lastElapsed >= 0 && elapsed > m_lastElapsed && elapsed - m_lastElapsed < 1.0) {
        m_estDist += (p.speed + m_lastSpeed) * 0.5 * (elapsed - m_lastElapsed);
    }
    m_lastElapsed = elapsed;
    m_lastSpeed = p.speed;

    if (me->inPits || p.lapInvalid) m_lapValid = false;

    // Crossing the line: the lap just done waits for its official time.
    if (me->totalLaps != m_lastLaps && me->lapDist >= 0 && me->lapDist < 200) {
        if (m_recording && m_lastLaps >= 0 && me->totalLaps == m_lastLaps + 1 && m_current.size() >= 10) {
            m_pending = m_current;
            m_pendingValid = m_lapValid;
            m_pendingSince = elapsed;
            m_lastLapSeen = me->lastLap;
        }
        m_current.clear();
        m_current.push_back({0, 0});
        m_recording = true;  // only reached near the line, so the lap is seen from its start
        m_lapValid = !me->inPits && !p.lapInvalid;
        m_lastLaps = me->totalLaps;
        m_estDist = me->lapDist;
    }

    if (m_recording && !m_current.empty() && m_estDist - m_current.back().distance >= kMinSampleSpacing &&
        lapTime > 0) {
        m_current.push_back({static_cast<float>(m_estDist), static_cast<float>(lapTime)});
    }

    if (m_pendingSince >= 0) {
        const double waited = elapsed - m_pendingSince;
        const double official = me->lastLap;
        if (waited > kValidateWindow) {
            m_pendingSince = -1;
        } else if (waited > kValidateAfter && official > 0) {
            m_lastLap = official;
            m_lastLapValid = m_pendingValid;
            if (m_pendingValid) {
                const double length = s.session.trackLength > 0 ? s.session.trackLength : m_pending.back().distance + 0.1;
                m_pending.push_back({static_cast<float>(std::max(length, static_cast<double>(m_pending.back().distance) + 0.1)),
                                     static_cast<float>(official)});
                if (m_sessionBest <= 0 || official < m_sessionBest) m_sessionBest = official;
                if (m_bestTime <= 0 || official < m_bestTime) {
                    m_best = m_pending;
                    m_bestTime = official;
                    newBest = true;
                }
            }
            m_pending.clear();
            m_pendingSince = -1;
        }
    }

    // The delta itself, lightly smoothed.
    const double ref = timeAt(m_best, m_estDist);
    out.deltaValid = ref >= 0 && lapTime > 0.3 && m_recording;
    if (out.deltaValid) {
        const double raw = lapTime - ref;
        m_delta += (raw - m_delta) * 0.35;
        // Trend: how fast the delta changes (per second), over about half a second.
        if (m_trendTime < 0 || elapsed < m_trendTime) {
            m_trendTime = elapsed;
            m_trendDelta = m_delta;
        } else if (elapsed - m_trendTime >= 0.5) {
            m_trend = (m_delta - m_trendDelta) / (elapsed - m_trendTime);
            m_trendTime = elapsed;
            m_trendDelta = m_delta;
        }
    } else {
        m_delta = 0;
        m_trend = 0;
    }
    out.delta = m_delta;
    out.deltaTrend = m_trend;
    out.bestLap = m_bestTime;
    out.sessionBest = m_sessionBest;
    out.lastLap = m_lastLap > 0 ? m_lastLap : me->lastLap;
    out.lastLapValid = m_lastLap > 0 ? m_lastLapValid : true;
    out.estimatedLap = out.deltaValid && m_bestTime > 0 ? m_bestTime + m_delta : 0;
    return newBest;
}

std::string DeltaTracker::serialize(const std::vector<Sample>& samples, double lapTime) {
    std::string out = "PVRBO-DELTA 1\n";
    char line[64];
    snprintf(line, sizeof line, "%.4f\n", lapTime);
    out += line;
    for (const auto& s : samples) {
        snprintf(line, sizeof line, "%.2f %.4f\n", s.distance, s.time);
        out += line;
    }
    return out;
}

bool DeltaTracker::parse(const std::string& text, std::vector<Sample>& samples, double& lapTime) {
    std::istringstream in(text);
    std::string magic;
    int version = 0;
    if (!(in >> magic >> version) || magic != "PVRBO-DELTA" || version != 1) return false;
    if (!(in >> lapTime) || !(lapTime > 0)) return false;
    samples.clear();
    Sample s;
    float lastDistance = -1;
    while (in >> s.distance >> s.time) {
        if (s.distance <= lastDistance || !std::isfinite(s.distance) || !std::isfinite(s.time)) return false;
        lastDistance = s.distance;
        samples.push_back(s);
    }
    return samples.size() >= 10;
}

// ---- Fuel / energy ---------------------------------------------------------------------------------------

void UsageTracker::resetLap() {
    m_lastLaps = -1;
    m_startAmount = -1;
    m_lastAmount = -1;
    m_usedThisLap = 0;
    m_lapClean = false;
}

float UsageTracker::perLap() const {
    if (m_laps.empty()) return m_remembered;
    float sum = 0;
    for (const float v : m_laps) sum += v;
    return sum / static_cast<float>(m_laps.size());
}

bool UsageTracker::update(const Snapshot& s, double estimatedLap, Derived::Usage& out) {
    const Car* me = s.playerCar();
    const Player& p = s.player;
    out = {};
    if (!me || !p.valid) return false;
    const float amount = m_energy ? p.virtualEnergy : p.fuel;
    const float capacity = m_energy ? 1.0f : p.fuelCapacity;
    if (m_energy && amount <= 0 && m_laps.empty() && m_remembered <= 0) return false;  // the car has no energy limit

    bool added = false;
    if (m_lastAmount >= 0) {
        const float diff = m_lastAmount - amount;
        if (diff > 0) {
            m_usedThisLap += diff;
        } else if (diff < -0.001f && p.speed < 1) {
            m_lapClean = false;  // refueled in the pits
        }
    }
    m_lastAmount = amount;
    if (me->inPits) m_lapClean = false;

    if (me->totalLaps != m_lastLaps && me->lapDist >= 0 && me->lapDist < 200) {
        if (m_lastLaps >= 0 && me->totalLaps == m_lastLaps + 1) {
            m_lastLapUsed = m_usedThisLap;
            if (m_lapClean && m_usedThisLap > 0) {
                m_laps.push_back(m_usedThisLap);
                while (static_cast<int>(m_laps.size()) > kUsageLaps) m_laps.pop_front();
                added = true;
            }
        }
        m_usedThisLap = 0;
        m_lapClean = !me->inPits;  // near the line, so the lap is seen from its start
        m_lastLaps = me->totalLaps;
        m_startAmount = amount;
    }

    out.valid = true;
    out.remaining = amount;
    out.capacity = capacity;
    out.perLap = perLap();
    out.lastLap = m_lastLapUsed;
    out.lapsLeft = out.perLap > 0 ? amount / out.perLap : 0;
    if (s.session.isRace() && out.perLap > 0) {
        const double laps = lapsToFinish(s, estimatedLap);
        if (laps >= 0) {
            out.toFinish = static_cast<float>(laps * out.perLap - amount);
            out.toFinishValid = true;
        }
    }
    return added;
}

double lapsToFinish(const Snapshot& s, double lapTime) {
    const Car* me = s.playerCar();
    if (!me) return -1;
    const double length = s.session.trackLength;
    const double fraction = length > 0 ? std::clamp(me->lapDist / length, 0.0, 1.0) : 0;
    if (s.session.lapRace()) return std::max(0.0, s.session.maxLaps - me->totalLaps - fraction);
    if (!(lapTime > 0) || s.session.timeRemaining < 0) return -1;
    // The race ends at the first line crossing after the timer runs out.
    const double full = std::ceil(fraction + s.session.timeRemaining / lapTime);
    return std::max(0.0, full - fraction);
}

std::string comboKey(const Snapshot& s) {
    const Car* me = s.playerCar();
    std::string key = s.session.track + " - " + (me ? me->carClass : std::string("unknown"));
    for (char& c : key) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
            c == '|') {
            c = '_';
        }
    }
    return key;
}

}  // namespace pd::sim
