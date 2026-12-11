#pragma once

// Values worked out over a session from successive snapshots, like TinyPedal's delta and fuel modules:
//  - DeltaTracker records the lap as (distance, time) samples and compares the current lap with the best
//    valid one of the session (serialize/parse can keep a lap across sessions; the overlay doesn't).
//  - UsageTracker measures fuel or virtual energy used per green lap and how much is left / needed.
// Pure and deterministic (time comes from the game's clock), so they're unit tested.

#include <deque>
#include <string>
#include <vector>

#include "sim/simdata.h"

namespace pd::sim {

class DeltaTracker {
public:
    struct Sample {
        float distance = 0;  // meters into the lap
        float time = 0;      // seconds into the lap
    };

    // Forgets the current lap (car reset, session change). The best lap stays.
    void resetLap();
    // A new session: forgets the lap, the best lap and the session's laps.
    void resetSession();
    void setBest(std::vector<Sample> samples, double lapTime);
    void clearBest() { setBest({}, 0); }
    const std::vector<Sample>& best() const { return m_best; }
    double bestLapTime() const { return m_bestTime; }

    // Feed every snapshot while driving. Returns true when a new best lap was recorded (save it).
    bool update(const Snapshot& s, Derived& out);

    // Text format: "PVRBO-DELTA 1", the lap time, then one "distance time" pair per line.
    static std::string serialize(const std::vector<Sample>& samples, double lapTime);
    static bool parse(const std::string& text, std::vector<Sample>& samples, double& lapTime);

    // Time at `distance` on a recorded lap (linear between samples); < 0 if it can't be told.
    static double timeAt(const std::vector<Sample>& samples, double distance);

private:
    std::vector<Sample> m_best;
    double m_bestTime = 0;
    double m_sessionBest = 0;

    std::vector<Sample> m_current;
    bool m_recording = false;
    bool m_lapValid = true;
    int m_lastLaps = -1;
    double m_lastDist = -1, m_estDist = 0;
    double m_lastElapsed = -1;
    float m_lastSpeed = 0;

    // A finished lap waits for the game to publish its time, then becomes the best if faster.
    std::vector<Sample> m_pending;
    bool m_pendingValid = false;
    double m_pendingSince = -1;  // game time the lap ended
    double m_lastLapSeen = 0;

    double m_delta = 0, m_trendDelta = 0, m_trendTime = -1;
    double m_trend = 0;
    double m_lastLap = 0;
    bool m_lastLapValid = true;
};

class UsageTracker {
public:
    // energy = true tracks virtual energy (a fraction), else fuel (liters).
    explicit UsageTracker(bool energy) : m_energy(energy) {}

    void resetLap();
    // The per-lap figure remembered from earlier sessions on this track and class (0 = none).
    void setRemembered(float perLap) { m_remembered = perLap; }
    float perLap() const;

    // Feed every snapshot while driving; `estimatedLap` is the lap time to plan with (<= 0 unknown).
    // Returns true when a lap was added to the average (save perLap()).
    bool update(const Snapshot& s, double estimatedLap, Derived::Usage& out);

private:
    bool m_energy;
    float m_remembered = 0;
    std::deque<float> m_laps;  // recent green laps
    int m_lastLaps = -1;
    float m_startAmount = -1;  // at the start of this lap
    float m_lastAmount = -1;
    float m_usedThisLap = 0;
    bool m_lapClean = false;   // started at the line, no pit visit, no refuel
    float m_lastLapUsed = 0;
};

// Laps still to drive until the race ends, counted from where the player is now (lap fraction included).
// Lap races: laps left. Timed races: laps the timer allows at `lapTime`, rounded up to the line. < 0 unknown.
double lapsToFinish(const Snapshot& s, double lapTime);

// A file-name friendly key for "this track with this class" (TinyPedal's combo name).
std::string comboKey(const Snapshot& s);

}  // namespace pd::sim
