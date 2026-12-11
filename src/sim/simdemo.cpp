#include "sim/simdemo.h"

#include <algorithm>
#include <cmath>

#include "sim/lmuconvert.h"

namespace pd::sim {

namespace {
struct Entry {
    const char* driver;
    const char* vehicle;
    const char* carClass;
    double gapLeader;  // seconds behind the overall leader
    int lapsDown;
    double best;
    int stops;
};

// Overall order; the player is the GT3 in 11th.
constexpr Entry kField[] = {
    {"Alex Moreau", "#7 Prototype A", "Hypercar", 0, 0, 207.412, 2},
    {"Kenji Sato", "#8 Prototype A", "Hypercar", 4.318, 0, 207.866, 2},
    {"Luca Bianchi", "#50 Prototype B", "Hypercar", 11.902, 0, 208.104, 2},
    {"Tom Harris", "#6 Prototype C", "Hypercar", 37.551, 0, 208.512, 3},
    {"Nina Weber", "#12 Prototype D", "Hypercar", 61.207, 0, 209.330, 2},
    {"Pierre Laurent", "#35 Prototype E", "Hypercar", 0, 1, 210.901, 3},
    {"Sofia Rossi", "#22 LMP2 Oreca", "LMP2", 0, 2, 215.774, 2},
    {"Jan Novak", "#28 LMP2 Oreca", "LMP2", 22.6, 2, 216.002, 2},
    {"Marco Ricci", "#91 GT3 Coupe", "LMGT3", 0, 5, 233.548, 2},
    {"Emma Clarke", "#55 GT3 Berlinetta", "LMGT3", 8.904, 5, 233.915, 2},
    {"You", "#77 GT3 Roadster", "LMGT3", 15.233, 5, 234.181, 2},
    {"Diego Alvarez", "#46 GT3 Sport", "LMGT3", 16.105, 5, 234.240, 2},
    {"Hannah Becker", "#92 GT3 Coupe", "LMGT3", 27.880, 5, 234.702, 3},
    {"Oliver Smith", "#81 GT3 Berlinetta", "LMGT3", 49.610, 5, 235.330, 2},
    {"Yuki Tanaka", "#60 GT3 Sport", "LMGT3", 0, 6, 236.115, 2},
};
constexpr int kPlayer = 10;
constexpr double kTrackLength = 13626;
constexpr double kPi = 3.14159265358979;

// A track that is a big circle, so cars near on the lap are near in the world too.
void place(Car& c, double dist, double lateral) {
    const double radius = kTrackLength / (2 * kPi);
    const double a = dist / radius;
    c.worldX = std::cos(a) * (radius + lateral);
    c.worldY = std::sin(a) * (radius + lateral);
    // Heading as convertLmu reads it (atan2 on the orientation), tangent to the circle.
    c.yaw = -a;
}
}  // namespace

void makeDemo(double t, Snapshot& s, Derived& d) {
    s = Snapshot{};
    d = Derived{};
    s.connected = true;
    s.onTrack = true;
    s.demo = true;
    s.version = static_cast<uint64_t>(t * 30);

    Session& se = s.session;
    se.track = "Circuit de la Sarthe";
    se.type = 10;
    se.trackLength = kTrackLength;
    se.currentET = 3 * 3600 + t;
    se.endET = 6 * 3600;
    se.timeRemaining = static_cast<float>(se.endET - se.currentET);
    se.maxLaps = 2147483647;
    se.gamePhase = 5;
    se.ambientC = 23;
    se.trackC = 34;

    const double playerDist = std::fmod(5200 + t * 58.0, kTrackLength);
    const double playerLap = 234.4;
    int index = 0;
    for (const Entry& e : kField) {
        Car c;
        c.id = index + 1;
        c.driver = e.driver;
        c.vehicle = e.vehicle;
        c.carClass = e.carClass;
        c.place = index + 1;
        c.bestLap = e.best;
        c.lastLap = e.best + 0.6 + 0.4 * std::sin(index * 1.7);
        c.estimatedLapTime = e.best + 0.5;
        c.timeBehindLeader = e.gapLeader;
        c.lapsBehindLeader = e.lapsDown;
        c.pitStops = e.stops;
        c.isPlayer = index == kPlayer;
        c.inPits = index == 13;
        // Where they are relative to the player: a time offset converted with their own lap time.
        const double offsetS = index == kPlayer ? 0
                               : index == 11 ? -0.14 + 0.06 * std::sin(t * 0.6)  // the GT3 right behind, closing
                               : index == 9  ? 1.6 + 0.2 * std::sin(t * 0.4)
                               : index == 2  ? -2.4 + std::fmod(t * 0.25, 5.0)  // a Hypercar coming through
                                             : std::fmod(index * 37.3, playerLap) - playerLap / 2;
        double dist = playerDist + offsetS * (kTrackLength / playerLap);
        int lapAdjust = 0;
        while (dist >= kTrackLength) {
            dist -= kTrackLength;
            ++lapAdjust;
        }
        while (dist < 0) {
            dist += kTrackLength;
            --lapAdjust;
        }
        c.lapDist = dist;
        c.totalLaps = 50 - e.lapsDown + lapAdjust;
        c.timeIntoLap = dist / kTrackLength * playerLap;
        c.speed = static_cast<float>(60 + 8 * std::sin(t * 0.7 + index));
        const double lateral = index == 2 ? 3.2 : index == 11 ? -0.4 : 0;
        place(c, dist, lateral);
        s.cars.push_back(c);
        ++index;
    }
    s.playerIndex = kPlayer;
    assignClassPlaces(s.cars);

    Player& p = s.player;
    p.valid = true;
    const double phase = t * 0.9;
    p.throttle = static_cast<float>(std::clamp(0.55 + 0.55 * std::sin(phase), 0.0, 1.0));
    p.brake = static_cast<float>(std::clamp(-0.9 * std::sin(phase) - 0.25, 0.0, 1.0));
    p.rawThrottle = p.throttle;
    p.rawBrake = std::min(1.0f, p.brake * 1.08f);
    p.clutch = 0;
    p.steering = static_cast<float>(0.35 * std::sin(t * 0.55));
    p.steeringRangeDeg = 480;
    p.maxGears = 6;
    p.gear = 2 + static_cast<int>(std::fmod(t * 0.6, 4.0));
    p.maxRpm = 8500;
    p.rpm = static_cast<float>(5200 + 3000 * std::fmod(t * 0.6, 1.0));
    p.speed = s.cars[kPlayer].speed;
    p.fuelCapacity = 100;
    p.fuel = static_cast<float>(61.4 - std::fmod(t * 0.02, 20.0));
    p.virtualEnergy = static_cast<float>(0.62 - std::fmod(t * 0.0003, 0.3));
    p.waterC = 88;
    p.oilC = 104;
    p.rearBrakeBias = 0.452f;
    p.tc = 4;
    p.tcMax = 11;
    p.tcCut = 3;
    p.tcCutMax = 11;
    p.abs = 6;
    p.absMax = 11;
    p.motorMap = 2;
    p.motorMapMax = 5;
    p.absActive = p.brake > 0.8f;
    p.tcActive = p.throttle > 0.95f && std::sin(t * 3) > 0.6;
    p.lapNumber = 51;
    p.currentLapTime = s.cars[kPlayer].timeIntoLap;
    p.frontCompound = "Medium";
    p.rearCompound = "Medium";
    for (int w = 0; w < 4; ++w) {
        Wheel& wh = p.wheels[w];
        const bool front = w < 2;
        const double base = front ? 88 : 84;
        for (int k = 0; k < 3; ++k) {
            wh.surfaceC[k] = static_cast<float>(base + (k - 1) * (w % 2 == 0 ? -4 : 4) + 3 * std::sin(t * 0.3 + w + k));
        }
        wh.carcassC = static_cast<float>(base - 2);
        wh.pressureKpa = static_cast<float>(front ? 174.5 + 0.8 * std::sin(t * 0.2 + w) : 171.2);
        wh.wear = front ? 0.82f - 0.03f * w : 0.88f - 0.02f * w;
        wh.brakeC = static_cast<float>((front ? 520 : 430) + 140 * p.brake);
        wh.optimalC = 90;
    }

    // Some damage: a dented front left and left side, a slightly bent front right.
    p.dents = {1, 2, 1, 0, 0, 0, 0, 0};
    p.aeroDamage = 0.12f;
    p.suspensionDamage = {0.0f, 0.18f, 0.0f, 0.02f};

    d.deltaValid = true;
    d.delta = 0.42 * std::sin(t * 0.21) - 0.08;
    d.deltaTrend = 0.088 * std::cos(t * 0.21);
    d.bestLap = 234.181;
    d.sessionBest = 234.181;
    d.lastLap = 234.877;
    d.lastLapValid = true;
    d.estimatedLap = d.bestLap + d.delta;

    d.fuel.valid = true;
    d.fuel.remaining = p.fuel;
    d.fuel.capacity = p.fuelCapacity;
    d.fuel.perLap = 6.84f;
    d.fuel.lastLap = 6.91f;
    d.fuel.lapsLeft = p.fuel / d.fuel.perLap;
    d.fuel.toFinish = 112.6f - p.fuel;
    d.fuel.toFinishValid = true;
    d.energy.valid = true;
    d.energy.remaining = p.virtualEnergy;
    d.energy.capacity = 1;
    d.energy.perLap = 0.0612f;
    d.energy.lastLap = 0.0618f;
    d.energy.lapsLeft = p.virtualEnergy / d.energy.perLap;
    d.energy.toFinish = 0.9f;
    d.energy.toFinishValid = true;
}

}  // namespace pd::sim
