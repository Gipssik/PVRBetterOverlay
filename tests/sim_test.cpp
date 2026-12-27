#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include "sim/damage.h"
#include "sim/lmuconvert.h"
#include "sim/simcalc.h"
#include "sim/simdemo.h"
#include "sim/trackers.h"

using namespace pd;
using namespace pd::sim;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static bool near(double a, double b, double eps = 0.01) { return std::fabs(a - b) < eps; }

static void strings() {
    const char utf8[8] = {'J', static_cast<char>(0xC3), static_cast<char>(0xBC), 'r', ' ', ' ', 0, 'x'};
    CHECK(gameString(utf8, sizeof utf8) == "J\xC3\xBCr");
    const char latin1[4] = {'J', static_cast<char>(0xFC), 'r', 0};  // "Jür" in Latin-1
    CHECK(gameString(latin1, sizeof latin1) == "J\xC3\xBCr");
    const char full[3] = {'a', 'b', 'c'};  // no terminator
    CHECK(gameString(full, sizeof full) == "abc");
    CHECK(widen("J\xC3\xBCr") == L"Jür");
    CHECK(displayName("Alex Moreau", true) == L"A. Moreau");
    CHECK(displayName("Alex", true) == L"Alex");
}

static void formatting() {
    CHECK(formatLapTime(234.181) == L"3:54.181");
    CHECK(formatLapTime(52.3, 1) == L"52.3");
    CHECK(formatLapTime(0) == L"-:--.---");
    CHECK(formatDelta(-0.4567) == L"-0.457");
    CHECK(formatDelta(1.2, 2) == L"+1.20");
}

static void convert() {
    auto data = std::make_unique<lmu::ObjectOut>();
    std::memset(data.get(), 0, sizeof(lmu::ObjectOut));
    auto& info = data->scoring.scoringInfo;
    strcpy_s(info.trackName, "Spa");
    info.numVehicles = 3;
    info.lapDist = 7004;
    info.session = 10;
    const char* classes[] = {"Hypercar", "LMGT3", "LMGT3"};
    const int places[] = {1, 3, 2};
    for (int i = 0; i < 3; ++i) {
        auto& v = data->scoring.vehScoringInfo[i];
        v.id = 10 + i;
        std::snprintf(v.driverName, sizeof v.driverName, "Driver %d", i);
        strcpy_s(v.vehicleClass, classes[i]);
        v.place = static_cast<uint8_t>(places[i]);
        v.sector = static_cast<int8_t>(i);
    }
    data->scoring.vehScoringInfo[1].isPlayer = 1;
    // Telemetry in another order than scoring.
    data->telemetry.activeVehicles = 3;
    data->telemetry.playerHasVehicle = 1;
    data->telemetry.playerVehicleIdx = 0;  // wrong hint: found by slot id instead
    for (int t = 0; t < 3; ++t) data->telemetry.telemInfo[t].id = 12 - t;
    auto& me = data->telemetry.telemInfo[1];  // id 11
    me.gear = 3;
    me.fuel = 42.5;
    me.wheels[0].temperature[1] = 363.15;
    me.wheels[2].wear = 0.75;
    me.elapsedTime = 100;
    me.lapStartET = 60;
    // Positions come from telemetry where a car has some (id 12 is scoring index 2), velocity turned to world.
    data->scoring.vehScoringInfo[2].pos = {100, 0, 100};
    auto& other = data->telemetry.telemInfo[0];
    other.pos = {5, 0, -7};
    other.ori[0] = {1, 0, 0};
    other.ori[1] = {0, 1, 0};
    other.ori[2] = {0, 0, 1};
    other.localVel = {1, 0, -2};

    Snapshot s;
    CHECK(convertLmu(*data, s));
    CHECK(s.session.track == "Spa");
    CHECK(s.cars.size() == 3);
    CHECK(s.playerIndex == 1);
    CHECK(s.player.valid && s.player.gear == 3 && near(s.player.fuel, 42.5));
    CHECK(near(s.player.wheels[0].surfaceC[1], 90.0));
    CHECK(near(s.player.wheels[2].wear, 0.75));
    CHECK(near(s.player.currentLapTime, 40));
    CHECK(s.cars[0].classPlace == 1);  // only Hypercar
    CHECK(s.cars[2].classPlace == 1);  // P2 overall, first GT3
    CHECK(s.cars[1].classPlace == 2);
    CHECK(s.cars[0].sector == 2 && s.cars[1].sector == 0 && s.cars[2].sector == 1);
    CHECK(near(s.cars[2].worldX, 5) && near(s.cars[2].worldY, 7));
    CHECK(near(s.cars[2].velX, 1) && near(s.cars[2].velY, 2));

    info.numVehicles = 200;  // garbage
    CHECK(!convertLmu(*data, s));
}

static void relative() {
    Snapshot s;
    Derived d;
    makeDemo(10, s, d);
    const auto rows = computeRelative(s, 3, 3);
    CHECK(rows.size() == 7);
    int playerRow = -1;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (rows[i].car == s.playerIndex) playerRow = i;
    }
    CHECK(playerRow == 3);
    for (int i = 0; i + 1 < static_cast<int>(rows.size()); ++i) CHECK(rows[i].gap >= rows[i + 1].gap);
    // The GT3 right behind is the first row under the player, on the same lap.
    CHECK(rows[4].car == 11 && rows[4].gap < 0 && rows[4].lapDiff == 0);
    // A Hypercar several laps ahead shows its lap difference.
    for (const auto& r : rows) {
        if (r.car >= 0 && r.car < 5) CHECK(r.lapDiff == 5);
    }
}

static void standings() {
    Snapshot s;
    Derived d;
    makeDemo(0, s, d);
    StandingsOptions o;
    o.playerClassRows = 5;
    o.topRows = 2;
    o.otherClassRows = 2;
    const auto rows = computeStandings(s, o);
    // Player's class first: GT3 leader, P2, then a gap and a window around the player (P3 in class).
    CHECK(!rows.empty() && rows[0].car == 8 && rows[0].classHeader);
    bool hasPlayer = false;
    for (const auto& r : rows) hasPlayer |= r.car == s.playerIndex;
    CHECK(hasPlayer);
    int headers = 0;
    for (const auto& r : rows) headers += r.classHeader ? 1 : 0;
    CHECK(headers == 3);  // LMGT3, Hypercar, LMP2
    // Race gaps are relative to the class leader.
    for (const auto& r : rows) {
        if (r.car == s.playerIndex) CHECK(near(r.gapToLeader, 15.233) && r.lapsToLeader == 0);
    }
}

static void radar() {
    Snapshot s;
    s.cars.resize(3);
    s.playerIndex = 0;
    s.cars[0].isPlayer = true;
    // The demo's convention: heading -a for a car going around a circle at angle a; at a = 0 it drives along +y.
    s.cars[0].yaw = 0;
    s.cars[1].worldY = 8;   // straight ahead
    s.cars[2].worldX = 3;   // alongside
    s.cars[2].worldY = 1;
    const auto r = computeRadar(s, 30);
    CHECK(r.cars.size() == 2);
    for (const auto& c : r.cars) {
        if (c.car == 1) CHECK(near(c.y, -8, 1e-6) && near(c.x, 0, 1e-6));
    }
    CHECK(r.leftOverlap || r.rightOverlap);
    CHECK(near(r.nearest, std::hypot(3, 1)));
}

// A lap of `length` meters at constant `speed` (or a slower first half), fed every 50 ms.
struct Driver {
    Snapshot s;
    double time = 0;
    double lapStart = 0;
    Driver() {
        s.cars.resize(1);
        s.playerIndex = 0;
        s.cars[0].isPlayer = true;
        s.session.trackLength = 1000;
        s.player.valid = true;
    }
    template <class Fn>
    void drive(double fromDist, double toDist, double speed, Fn&& feed) {
        for (double dist = fromDist; dist < toDist; dist += speed * 0.05) {
            time += 0.05;
            s.cars[0].lapDist = dist;
            s.player.speed = static_cast<float>(speed);
            s.player.elapsed = time;
            s.player.currentLapTime = time - lapStart;
            feed();
        }
    }
    template <class Fn>
    void crossLine(double lastLap, Fn&& feed) {
        s.cars[0].totalLaps += 1;
        lapStart = time;
        // The official time comes a moment later.
        drive(0, 60, 50, feed);
        s.cars[0].lastLap = lastLap;
        drive(60, 120, 50, feed);
    }
};

static void delta() {
    Driver dr;
    DeltaTracker t;
    Derived d;
    bool newBest = false;
    auto feed = [&] { newBest |= t.update(dr.s, d); };
    dr.drive(500, 1000, 50, feed);  // joined mid-lap: not recorded
    dr.crossLine(0, feed);
    dr.drive(120, 1000, 50, feed);  // a 20 s lap
    CHECK(!newBest);
    dr.crossLine(20.0, feed);
    CHECK(newBest && near(t.bestLapTime(), 20.0));
    CHECK(t.best().size() > 50);
        dr.drive(120, 500, 40, feed);
    CHECK(d.deltaValid);
    // 120 m at the best pace, then 380 m at 40 instead of 50 m/s: 9.5 s against 7.6 s.
    CHECK(near(d.delta, 1.9, 0.15));
    CHECK(d.deltaTrend > 0);  // losing time
    CHECK(near(d.estimatedLap, 20.0 + d.delta, 1e-9));

    // Round trip of the saved lap.
    const std::string text = DeltaTracker::serialize(t.best(), t.bestLapTime());
    std::vector<DeltaTracker::Sample> samples;
    double lapTime = 0;
    CHECK(DeltaTracker::parse(text, samples, lapTime));
    CHECK(near(lapTime, 20.0) && samples.size() == t.best().size());
    CHECK(near(DeltaTracker::timeAt(samples, 500), 10.0, 0.2));  // the test driver adds a step at each phase
    CHECK(!DeltaTracker::parse("garbage", samples, lapTime));
}

static void deltaInvalidLap() {
    Driver dr;
    DeltaTracker t;
    Derived d;
    bool newBest = false;
    auto feed = [&] { newBest |= t.update(dr.s, d); };
    dr.drive(0, 1000, 50, feed);
    dr.crossLine(0, feed);
    dr.s.player.lapInvalid = true;  // track limits
    dr.drive(120, 1000, 50, feed);
    dr.s.player.lapInvalid = false;
    dr.crossLine(20.0, feed);
    CHECK(!newBest && t.bestLapTime() == 0);
    CHECK(!d.lastLapValid);
}

static void usage() {
    Driver dr;
    UsageTracker fuel(false);
    Derived::Usage u;
    dr.s.player.fuelCapacity = 100;
    dr.s.player.fuel = 50;
    bool added = false;
    // 2 liters per 1000 m lap.
    auto feed = [&] {
        dr.s.player.fuel = static_cast<float>(50 - 2.0 * (dr.s.cars[0].totalLaps + dr.s.cars[0].lapDist / 1000.0));
        added |= fuel.update(dr.s, 20, u);
    };
    dr.drive(500, 1000, 50, feed);
    dr.crossLine(0, feed);  // the first lap seen from the line
    dr.drive(120, 1000, 50, feed);
    dr.crossLine(20, feed);
    CHECK(added);
    CHECK(near(u.perLap, 2.0, 0.05));
    CHECK(near(u.lapsLeft, u.remaining / 2.0, 0.1));
    CHECK(!u.toFinishValid);  // not a race

    dr.s.session.type = 10;
    dr.s.session.maxLaps = 10;
    dr.s.session.endET = 0;
    fuel.update(dr.s, 20, u);
    CHECK(u.toFinishValid);
    const double laps = lapsToFinish(dr.s, 20);
    CHECK(near(laps, 10 - dr.s.cars[0].totalLaps - dr.s.cars[0].lapDist / 1000.0, 0.01));
}

static void timedRace() {
    Snapshot s;
    s.cars.resize(1);
    s.playerIndex = 0;
    s.session.type = 12;
    s.session.trackLength = 1000;
    s.session.maxLaps = 2147483647;
    s.session.endET = 3600;
    s.session.timeRemaining = 95;
    s.cars[0].lapDist = 250;  // a quarter in
    // 95 s at 40 s laps from 0.25: the timer ends during the 3rd lap from now -> line at 3.0 -> 2.75 laps.
    CHECK(near(lapsToFinish(s, 40), 2.75));
    CHECK(lapsToFinish(s, 0) < 0);
}

static void deltaSession() {
    DeltaTracker t;
    std::vector<DeltaTracker::Sample> lap;
    for (int i = 0; i <= 20; ++i) lap.push_back({i * 100.0f, i * 5.0f});
    t.setBest(lap, 100);
    CHECK(t.bestLapTime() == 100);
    t.resetSession();
    CHECK(t.bestLapTime() == 0 && t.best().empty());
}

static void damage() {
    sim::Player p;
    // Nothing known about aero and suspension, nothing else broken.
    CHECK(!sim::damageKnown(p));
    CHECK(sim::damageItems(p).empty());
    p.aeroDamage = 0;
    p.suspensionDamage = {0, 0, 0, 0.004f};  // reads 0%
    CHECK(sim::damageKnown(p));
    CHECK(sim::damageItems(p).empty());

    // A bent front right says so, and which turns it hurts in.
    p.suspensionDamage[1] = 0.45f;
    auto items = sim::damageItems(p);
    CHECK(items.size() == 1);
    CHECK(items[0].kind == sim::DamageKind::Suspension && items[0].where == 1);
    CHECK(items[0].name == L"FR 45%");
    CHECK(items[0].tip == L"Pulls aside, less grip in lefts");

    // One dented corner is named; more of the front is one item at the worst part.
    p = {};
    p.dents[7] = 1;  // front right
    items = sim::damageItems(p);
    CHECK(items.size() == 1 && items[0].where == sim::kFrontRight && items[0].name == L"FRONT RIGHT");
    p.dents[1] = 2;  // front left
    items = sim::damageItems(p);
    CHECK(items.size() == 1 && items[0].where == sim::kFrontLeft && items[0].name == L"FRONT");
    p.dents[0] = 2;  // the middle, as bad
    CHECK(sim::damageItems(p)[0].where == sim::kFront);
    CHECK(near(sim::bodyDamage(p), 5 / 16.0));

    // A lost wheel is all there is to say about its corner.
    p = {};
    p.wheels[2].detached = p.wheels[2].flat = true;
    p.suspensionDamage[2] = 1;
    p.partDetached = true;
    items = sim::damageItems(p);
    CHECK(items.size() == 2);
    CHECK(items[0].kind == sim::DamageKind::WheelOff && items[0].name == L"RL");
    CHECK(items[1].kind == sim::DamageKind::WingOff);
}

int main() {
    strings();
    formatting();
    convert();
    relative();
    standings();
    radar();
    delta();
    deltaInvalidLap();
    usage();
    timedRace();
    deltaSession();
    damage();
    if (g_failures) {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("sim_test: all passed\n");
    return 0;
}
