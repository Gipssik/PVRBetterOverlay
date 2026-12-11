#include "sim/lmuconvert.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace pd::sim {

namespace {
float finite(double v, float fallback = 0) { return std::isfinite(v) ? static_cast<float>(v) : fallback; }
double finiteD(double v, double fallback = 0) { return std::isfinite(v) ? v : fallback; }
float kelvinToC(double k) { return k > 0 && std::isfinite(k) ? static_cast<float>(k - 273.15) : 0.0f; }

bool validUtf8(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        const int extra = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xE ? 2 : (c >> 3) == 0x1E ? 3 : -1;
        if (extra < 0 || i + static_cast<size_t>(extra) >= s.size()) return false;
        for (int k = 1; k <= extra; ++k) {
            if ((static_cast<unsigned char>(s[i + k]) >> 6) != 0x2) return false;
        }
        i += static_cast<size_t>(extra) + 1;
    }
    return true;
}

// Heading on the ground plane, as TinyPedal reads it: atan2 of the orientation matrix's third row.
double headingOf(const lmu::Vec3 (&ori)[3]) { return finiteD(std::atan2(ori[2].x, ori[2].z)); }

float speedOf(const lmu::Vec3& v) { return finite(std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z)); }

// Position, heading and world velocity (the orientation rows rotate local vectors into the world), on the
// radar's axes: x = world x, y = -world z.
template <typename V>
void placeCar(Car& c, const V& v) {
    c.worldX = finiteD(v.pos.x);
    c.worldY = -finiteD(v.pos.z);
    c.yaw = headingOf(v.ori);
    const lmu::Vec3& l = v.localVel;
    c.velX = finiteD(v.ori[0].x * l.x + v.ori[0].y * l.y + v.ori[0].z * l.z);
    c.velY = -finiteD(v.ori[2].x * l.x + v.ori[2].y * l.y + v.ori[2].z * l.z);
}
}  // namespace

std::string gameString(const char* text, size_t size) {
    size_t n = 0;
    while (n < size && text[n] != 0) ++n;
    while (n > 0 && (text[n - 1] == ' ' || text[n - 1] == '\t')) --n;
    std::string s(text, n);
    if (validUtf8(s)) return s;
    std::string out;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back(static_cast<char>(0xC0 | (c >> 6)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

void assignClassPlaces(std::vector<Car>& cars) {
    std::vector<size_t> order(cars.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const int pa = cars[a].place > 0 ? cars[a].place : 9999, pb = cars[b].place > 0 ? cars[b].place : 9999;
        return pa < pb;
    });
    std::map<std::string, int> counters;
    for (const size_t i : order) cars[i].classPlace = ++counters[cars[i].carClass];
}

bool convertLmu(const lmu::ObjectOut& data, Snapshot& out) {
    const auto& info = data.scoring.scoringInfo;
    const int count = info.numVehicles;
    if (count < 0 || count > lmu::kMaxVehicles) return false;

    Session& s = out.session;
    s.track = gameString(info.trackName, sizeof info.trackName);
    s.type = info.session;
    s.currentET = finiteD(info.currentET);
    s.endET = finiteD(info.endET);
    s.timeRemaining = finite(info.sessionTimeRemaining, -1);
    s.maxLaps = info.maxLaps;
    s.trackLength = finiteD(info.lapDist);
    s.gamePhase = info.gamePhase;
    s.ambientC = finite(info.ambientTemp);
    s.trackC = finite(info.trackTemp);
    s.raining = finite(info.raining);
    s.wetness = finite(info.avgPathWetness);

    // Telemetry is indexed separately from scoring; the slot id ties them together.
    const int teleCount = std::min<int>(data.telemetry.activeVehicles, lmu::kMaxVehicles);

    out.cars.clear();
    out.cars.reserve(count);
    out.playerIndex = -1;
    int playerTele = -1;
    for (int i = 0; i < count; ++i) {
        const lmu::VehicleScoring& v = data.scoring.vehScoringInfo[i];
        Car c;
        c.id = v.id;
        c.driver = gameString(v.driverName, sizeof v.driverName);
        c.vehicle = gameString(v.vehicleName, sizeof v.vehicleName);
        c.carClass = gameString(v.vehicleClass, sizeof v.vehicleClass);
        c.place = v.place;
        c.totalLaps = v.totalLaps;
        c.lapDist = finiteD(v.lapDist);
        c.bestLap = finiteD(v.bestLapTime);
        c.lastLap = finiteD(v.lastLapTime);
        c.timeBehindLeader = finiteD(v.timeBehindLeader);
        c.lapsBehindLeader = v.lapsBehindLeader;
        c.timeBehindNext = finiteD(v.timeBehindNext);
        c.lapsBehindNext = v.lapsBehindNext;
        c.timeIntoLap = finiteD(v.timeIntoLap);
        c.estimatedLapTime = finiteD(v.estimatedLapTime);
        c.pitStops = v.numPitstops;
        c.penalties = v.numPenalties;
        c.inPits = v.inPits != 0;
        c.inGarage = v.inGarageStall != 0;
        c.isPlayer = v.isPlayer != 0;
        c.finished = v.finishStatus != 0;
        c.blueFlag = v.flag == 6;
        c.speed = speedOf(v.localVel);
        placeCar(c, v);  // replaced with telemetry below where there is some
        c.sector = v.sector == 0 ? 2 : v.sector - 1;
        if (c.isPlayer && out.playerIndex < 0) out.playerIndex = i;
        out.cars.push_back(std::move(c));
    }
    assignClassPlaces(out.cars);

    // Scoring positions only move a few times a second, so a radar drawn from them jumps; telemetry has every
    // car every frame (TinyPedal reads it the same way). Matched by slot id.
    for (int t = 0; t < teleCount; ++t) {
        const lmu::VehicleTelemetry& tv = data.telemetry.telemInfo[t];
        for (Car& c : out.cars) {
            if (c.id != tv.id) continue;
            placeCar(c, tv);
            c.speed = speedOf(tv.localVel);
            break;
        }
    }

    // The player's telemetry; prefer the game's own index, check it by slot id.
    Player& p = out.player;
    p = Player{};
    if (out.playerIndex >= 0 && data.telemetry.playerHasVehicle) {
        const int id = out.cars[out.playerIndex].id;
        const int hinted = data.telemetry.playerVehicleIdx;
        if (hinted < teleCount && data.telemetry.telemInfo[hinted].id == id) {
            playerTele = hinted;
        } else {
            for (int t = 0; t < teleCount; ++t) {
                if (data.telemetry.telemInfo[t].id == id) {
                    playerTele = t;
                    break;
                }
            }
        }
    }
    if (playerTele >= 0) {
        const lmu::VehicleTelemetry& t = data.telemetry.telemInfo[playerTele];
        p.valid = true;
        p.gear = t.gear;
        p.maxGears = t.maxGears;
        p.rpm = finite(t.engineRPM);
        p.maxRpm = finite(t.engineMaxRPM);
        p.speed = speedOf(t.localVel);
        p.throttle = finite(t.filteredThrottle);
        p.brake = finite(t.filteredBrake);
        p.clutch = finite(t.filteredClutch);
        p.rawThrottle = finite(t.unfilteredThrottle);
        p.rawBrake = finite(t.unfilteredBrake);
        p.rawClutch = finite(t.unfilteredClutch);
        p.steering = finite(t.unfilteredSteering);
        p.steeringRangeDeg = finite(t.physicalSteeringWheelRange);
        p.fuel = finite(t.fuel);
        p.fuelCapacity = finite(t.fuelCapacity);
        p.virtualEnergy = finite(t.virtualEnergy);
        p.batteryCharge = finite(t.batteryChargeFraction);
        p.waterC = finite(t.engineWaterTemp);
        p.oilC = finite(t.engineOilTemp);
        p.rearBrakeBias = finite(t.rearBrakeBias);
        p.tc = t.tc;
        p.tcMax = t.tcMax;
        p.tcCut = t.tcCut;
        p.tcCutMax = t.tcCutMax;
        p.tcSlip = t.tcSlip;
        p.tcSlipMax = t.tcSlipMax;
        p.abs = t.abs;
        p.absMax = t.absMax;
        p.motorMap = t.motorMap;
        p.motorMapMax = t.motorMapMax;
        p.absActive = t.absActive != 0;
        p.tcActive = t.tcActive != 0;
        p.limiter = t.speedLimiterActive != 0;
        p.lapInvalid = t.lapInvalidated != 0;
        p.deltaBest = finiteD(t.deltaBest);
        p.lapStartET = finiteD(t.lapStartET);
        p.elapsed = finiteD(t.elapsedTime);
        p.lapNumber = t.lapNumber;
        p.currentLapTime = std::max(0.0, p.elapsed - p.lapStartET);
        p.frontCompound = gameString(t.frontTireCompoundName, sizeof t.frontTireCompoundName);
        p.rearCompound = gameString(t.rearTireCompoundName, sizeof t.rearTireCompoundName);
        for (int w = 0; w < 4; ++w) {
            const lmu::Wheel& src = t.wheels[w];
            Wheel& dst = p.wheels[w];
            for (int k = 0; k < 3; ++k) dst.surfaceC[k] = kelvinToC(src.temperature[k]);
            dst.carcassC = kelvinToC(src.tireCarcassTemperature);
            dst.pressureKpa = finite(src.pressure);
            dst.wear = finite(src.wear, 1);
            dst.brakeC = finite(src.brakeTemp);
            dst.optimalC = finite(src.optimalTemp);
            dst.flat = src.flat != 0;
            dst.detached = src.detached != 0;
        }
        for (int k = 0; k < 8; ++k) p.dents[k] = t.dentSeverity[k];
        p.partDetached = t.detached != 0;
        p.overheating = t.overheating != 0;
        p.lastImpactET = finiteD(t.lastImpactET);
        p.lastImpactMagnitude = finite(t.lastImpactMagnitude);
    }
    return true;
}

}  // namespace pd::sim
