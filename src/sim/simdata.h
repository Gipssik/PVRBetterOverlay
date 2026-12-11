#pragma once

// A game-agnostic snapshot of a racing sim session: what the widgets draw from. Filled from Le Mans Ultimate's
// shared memory today (lmuconvert), from demo data for previews and for arranging widgets without a game.
// Units: meters, seconds, m/s, Celsius, kPa, liters. Pure data, unit tested.

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace pd::sim {

// The clock snapshots are stamped with (seconds, steady).
inline double steadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Wheel {
    std::array<float, 3> surfaceC{};  // left, center, right (as the game reports them, not inner/outer)
    float carcassC = 0;
    float pressureKpa = 0;
    float wear = 1;        // remaining tread, 1 = new
    float brakeC = 0;
    float optimalC = 0;    // the compound's ideal temperature (0 = unknown)
    bool flat = false;
    bool detached = false;
};

// One car in the session (from scoring, plus telemetry where the game shares it).
struct Car {
    int id = -1;                 // slot id
    std::string driver;          // UTF-8
    std::string vehicle;         // UTF-8, entry name
    std::string carClass;        // UTF-8, e.g. "Hypercar", "LMGT3"
    int place = 0;               // overall, 1-based
    int classPlace = 0;          // within the class, 1-based (computed)
    int totalLaps = 0;           // completed laps
    double lapDist = 0;          // meters into the lap
    double bestLap = 0;          // seconds, <= 0 = none
    double lastLap = 0;
    double timeBehindLeader = 0;
    int lapsBehindLeader = 0;
    double timeBehindNext = 0;
    int lapsBehindNext = 0;
    double timeIntoLap = 0;      // game's estimate
    double estimatedLapTime = 0;
    int pitStops = 0;
    int penalties = 0;
    bool inPits = false;         // pit lane
    bool inGarage = false;
    bool isPlayer = false;
    bool finished = false;       // finish status: finished / dnf / dq
    bool blueFlag = false;
    float speed = 0;             // m/s
    // World position on the ground plane (x right/forward axes as TinyPedal uses them) and heading.
    // From telemetry when the game shares it for the car (fresh every frame), else from scoring (a few Hz).
    double worldX = 0, worldY = 0;
    double velX = 0, velY = 0;   // m/s on the same axes, for moving positions on between samples
    double yaw = 0;              // radians
    int sector = 0;              // 0, 1, 2
};

// The player's car in detail.
struct Player {
    int gear = 0;                // -1 reverse, 0 neutral
    int maxGears = 0;
    float rpm = 0, maxRpm = 0;
    float speed = 0;             // m/s
    float throttle = 0, brake = 0, clutch = 0;          // after driving aids (0..1)
    float rawThrottle = 0, rawBrake = 0, rawClutch = 0; // the pedals (0..1)
    float steering = 0;          // -1 left .. 1 right
    float steeringRangeDeg = 0;  // physical wheel range
    float fuel = 0, fuelCapacity = 0;   // liters
    float virtualEnergy = 0;     // 0..1, 0 = the car has none
    float batteryCharge = 0;     // 0..1
    float waterC = 0, oilC = 0;
    float rearBrakeBias = 0;     // fraction on the rear
    int tc = 0, tcMax = 0, tcCut = 0, tcCutMax = 0, tcSlip = 0, tcSlipMax = 0;
    int abs = 0, absMax = 0, motorMap = 0, motorMapMax = 0;
    bool absActive = false, tcActive = false, limiter = false;
    bool lapInvalid = false;
    double deltaBest = 0;        // the game's own delta to its best lap
    double lapStartET = 0, elapsed = 0;
    int lapNumber = 0;
    double currentLapTime = 0;   // seconds into this lap
    std::string frontCompound, rearCompound;
    std::array<Wheel, 4> wheels{};  // FL, FR, RL, RR
    // Damage. Dents as the game orders the 8 body parts (0 none, 1 some, 2 heavy).
    std::array<int, 8> dents{};
    bool partDetached = false;   // a body part came off (in LMU the rear wing)
    bool overheating = false;
    double lastImpactET = 0;     // game time of the last impact
    float lastImpactMagnitude = 0;
    // From the game's REST API (LMU): 0 intact .. 1 destroyed, < 0 unknown.
    float aeroDamage = -1;
    std::array<float, 4> suspensionDamage{-1, -1, -1, -1};  // FL, FR, RL, RR
    bool valid = false;          // telemetry for the player was found
};

struct Session {
    std::string track;           // UTF-8
    int type = 0;                // 0 testday, 1-4 practice, 5-8 qualifying, 9 warmup, 10-13 race
    double currentET = 0, endET = 0;
    float timeRemaining = 0;     // seconds, < 0 unknown
    int maxLaps = 0;
    double trackLength = 0;      // meters
    int gamePhase = 0;
    float ambientC = 0, trackC = 0;
    float raining = 0;           // 0..1
    float wetness = 0;           // average path wetness 0..1
    bool isRace() const { return type >= 10 && type <= 13; }
    // Lap-limited race (else timed).
    bool lapRace() const { return maxLaps > 0 && maxLaps < 10000 && endET <= 0; }
};

struct Snapshot {
    bool connected = false;      // the game's shared memory is there
    bool onTrack = false;        // driving (in realtime, player car present, data moving)
    bool demo = false;           // made-up data (previews, arranging widgets)
    Session session;
    Player player;
    std::vector<Car> cars;
    int playerIndex = -1;        // into cars
    uint64_t version = 0;        // bumps with every new snapshot
    double sampledAt = 0;        // steadySeconds() when this telemetry frame was first seen

    const Car* playerCar() const {
        return playerIndex >= 0 && playerIndex < static_cast<int>(cars.size()) ? &cars[playerIndex] : nullptr;
    }
};

// Values the overlay works out over time (delta best, fuel use), published with each snapshot.
struct Derived {
    // Delta to your best lap of this session (own recording).
    bool deltaValid = false;
    double delta = 0;            // seconds, negative = faster
    double deltaTrend = 0;       // seconds per second, negative = gaining
    double bestLap = 0;          // the recorded best of this session (<= 0 none)
    double sessionBest = 0;      // your best valid lap this session, as the game timed it
    double lastLap = 0;          // last completed lap (may be invalid)
    bool lastLapValid = true;
    double estimatedLap = 0;     // best + delta (<= 0 unknown)

    // Fuel (or virtual energy, as a fraction 0..1).
    struct Usage {
        bool valid = false;
        float remaining = 0;     // liters (fuel) or fraction (energy)
        float capacity = 0;
        float perLap = 0;        // average of recent green laps
        float lastLap = 0;       // used on the last lap
        float lapsLeft = 0;      // remaining / perLap
        float toFinish = 0;      // extra needed to finish the race (<= 0: enough), race sessions only
        bool toFinishValid = false;
    };
    Usage fuel, energy;
};

}  // namespace pd::sim
