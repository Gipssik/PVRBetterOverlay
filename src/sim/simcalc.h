#pragma once

// What the racing widgets show, worked out from a snapshot: the relative order around the player, the
// standings by class, and the cars near the player for the radar. Pure, unit tested. Formulas follow
// TinyPedal (GPL-3.0, https://github.com/TinyPedal/TinyPedal), which this overlay's racing widgets are modeled on.

#include <string>
#include <vector>

#include "sim/simdata.h"

namespace pd::sim {

// ---- Relative ------------------------------------------------------------------------------------------

struct RelativeRow {
    int car = -1;      // index into Snapshot::cars
    double gap = 0;    // seconds on track, > 0 ahead of the player, < 0 behind; 0 for the player
    int lapDiff = 0;   // laps ahead (+) / behind (-) the player in the race (not where they are on track)
};

// The player and up to `ahead` / `behind` cars nearest on track, ordered from the farthest ahead down to the
// farthest behind. Cars in the garage are left out. Empty without a player.
std::vector<RelativeRow> computeRelative(const Snapshot& s, int ahead, int behind);

// ---- Standings -----------------------------------------------------------------------------------------

struct StandingRow {
    int car = -1;              // index into Snapshot::cars; -1 = a gap in the list ("...")
    double gapToLeader = 0;    // seconds behind the class leader (race) or best-lap gap (other sessions)
    int lapsToLeader = 0;      // laps behind the class leader (race)
    double interval = 0;       // seconds behind the car ahead in the class (race)
    int lapsInterval = 0;
    bool classHeader = false;  // first row of a class (draw its name above / a separator)
};

struct StandingsOptions {
    int playerClassRows = 9;   // rows for the player's class: its top 3 and the cars around the player
    int otherClassRows = 3;    // rows for every other class (its top cars); 0 hides other classes
    int topRows = 3;           // always shown at the top of the player's class
};

// Classes in the order of their best car; the player's class first when `playerClassFirst`.
std::vector<StandingRow> computeStandings(const Snapshot& s, const StandingsOptions& options, bool playerClassFirst = true);

// ---- Radar ---------------------------------------------------------------------------------------------

struct RadarCar {
    int car = -1;
    double x = 0;          // meters to the right of the player
    double y = 0;          // meters behind the player (negative = ahead), screen-like
    double heading = 0;    // radians, relative to the player's heading
    double distance = 0;   // straight-line meters
};

struct RadarResult {
    std::vector<RadarCar> cars;       // within range, nearest last (drawn on top)
    bool leftOverlap = false, rightOverlap = false;      // a car alongside (overlapping lengthwise)
    float leftCloseness = 0, rightCloseness = 0;          // 0..1, 1 = touching
    double nearest = 1e9;
};

// `aheadS` moves every car on along its velocity first (the time since the sample was taken), so a radar drawn
// more often than the game shares data still moves smoothly.
RadarResult computeRadar(const Snapshot& s, double rangeM, double carLengthM = 4.6, double carWidthM = 2.0,
                         double aheadS = 0);

// ---- Helpers -------------------------------------------------------------------------------------------

// "1:52.347", "52.347", "-" for <= 0.
std::wstring formatLapTime(double seconds, int decimals = 3);
// "+1.234" / "-0.456", with the given decimals.
std::wstring formatDelta(double seconds, int decimals = 3);
// A display name: the driver's name, shortened to "J. Smith" when `shorten` and it has a space.
std::wstring displayName(const std::string& utf8, bool shorten);
std::wstring widen(const std::string& utf8);

}  // namespace pd::sim
