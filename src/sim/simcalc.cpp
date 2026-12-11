#include "sim/simcalc.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <map>
#include <set>

namespace pd::sim {

namespace {
// Wraps a value into [-period / 2, period / 2).
double wrapHalf(double v, double period) {
    if (period <= 0) return v;
    v = std::fmod(v + period * 0.5, period);
    if (v < 0) v += period;
    return v - period * 0.5;
}

double playerLapTime(const Car& me) {
    if (me.estimatedLapTime > 1) return me.estimatedLapTime;
    if (me.bestLap > 1) return me.bestLap;
    return 120.0;
}
}  // namespace

std::vector<RelativeRow> computeRelative(const Snapshot& s, int ahead, int behind) {
    std::vector<RelativeRow> rows;
    const Car* me = s.playerCar();
    if (!me) return rows;
    const double lap = playerLapTime(*me);
    const double length = s.session.trackLength;
    const double myProgress = me->totalLaps + (length > 0 ? me->lapDist / length : 0);

    std::vector<RelativeRow> others;
    for (int i = 0; i < static_cast<int>(s.cars.size()); ++i) {
        if (i == s.playerIndex) continue;
        const Car& c = s.cars[i];
        if (c.inGarage) continue;
        RelativeRow r;
        r.car = i;
        r.gap = wrapHalf(c.timeIntoLap - me->timeIntoLap, lap);
        if (length > 0) {
            // Whole laps between the two, after taking out where they are relative to each other on track.
            const double progressDiff = c.totalLaps + c.lapDist / length - myProgress;
            const double onTrack = wrapHalf(c.lapDist - me->lapDist, length) / length;
            r.lapDiff = static_cast<int>(std::lround(progressDiff - onTrack));
        }
        others.push_back(r);
    }
    std::vector<RelativeRow> front, back;
    for (const auto& r : others) (r.gap > 0 ? front : back).push_back(r);
    std::sort(front.begin(), front.end(), [](const auto& a, const auto& b) { return a.gap < b.gap; });  // nearest first
    std::sort(back.begin(), back.end(), [](const auto& a, const auto& b) { return a.gap > b.gap; });
    if (static_cast<int>(front.size()) > ahead) front.resize(std::max(0, ahead));
    if (static_cast<int>(back.size()) > behind) back.resize(std::max(0, behind));

    rows.assign(front.rbegin(), front.rend());  // farthest ahead on top
    rows.push_back({s.playerIndex, 0, 0});
    rows.insert(rows.end(), back.begin(), back.end());
    return rows;
}

std::vector<StandingRow> computeStandings(const Snapshot& s, const StandingsOptions& o, bool playerClassFirst) {
    std::vector<StandingRow> rows;
    if (s.cars.empty()) return rows;
    const bool race = s.session.isRace();

    // Cars by class, ordered by place.
    std::map<std::string, std::vector<int>> byClass;
    for (int i = 0; i < static_cast<int>(s.cars.size()); ++i) byClass[s.cars[i].carClass].push_back(i);
    std::vector<std::string> classes;
    for (auto& [name, list] : byClass) {
        std::sort(list.begin(), list.end(), [&](int a, int b) { return s.cars[a].classPlace < s.cars[b].classPlace; });
        classes.push_back(name);
    }
    auto bestPlace = [&](const std::string& c) {
        int best = 9999;
        for (const int i : byClass[c]) best = std::min(best, s.cars[i].place > 0 ? s.cars[i].place : 9999);
        return best;
    };
    std::sort(classes.begin(), classes.end(), [&](const auto& a, const auto& b) { return bestPlace(a) < bestPlace(b); });
    const Car* me = s.playerCar();
    if (me && playerClassFirst) {
        auto it = std::find(classes.begin(), classes.end(), me->carClass);
        if (it != classes.end()) std::rotate(classes.begin(), it, it + 1);
    }

    for (const auto& name : classes) {
        const auto& list = byClass[name];
        const bool mine = me && me->carClass == name;
        const int limit = mine ? o.playerClassRows : o.otherClassRows;
        if (limit <= 0) continue;
        const int n = static_cast<int>(list.size());

        // Which of the class's cars to show: the top ones, then a window centered on the player.
        std::set<int> shown;
        if (n <= limit) {
            for (int k = 0; k < n; ++k) shown.insert(k);
        } else if (mine) {
            const int top = std::min(o.topRows, limit);
            for (int k = 0; k < top; ++k) shown.insert(k);
            int mePos = 0;
            for (int k = 0; k < n; ++k) {
                if (list[k] == s.playerIndex) mePos = k;
            }
            const int window = limit - top;
            int start = std::clamp(mePos - window / 2, top, std::max(top, n - window));
            for (int k = start; k < start + window && k < n; ++k) shown.insert(k);
        } else {
            for (int k = 0; k < limit; ++k) shown.insert(k);
        }

        const Car& leader = s.cars[list[0]];
        int previous = -1;
        bool first = true;
        for (const int k : shown) {
            if (previous >= 0 && k != previous + 1) rows.push_back({-1});  // skipped cars
            const Car& c = s.cars[list[k]];
            StandingRow r;
            r.car = list[k];
            r.classHeader = first;
            first = false;
            if (race) {
                r.gapToLeader = c.timeBehindLeader - leader.timeBehindLeader;
                r.lapsToLeader = c.lapsBehindLeader - leader.lapsBehindLeader;
                if (k > 0) {
                    const Car& ahead = s.cars[list[k - 1]];
                    r.interval = c.timeBehindLeader - ahead.timeBehindLeader;
                    r.lapsInterval = c.lapsBehindLeader - ahead.lapsBehindLeader;
                }
            } else if (c.bestLap > 0 && leader.bestLap > 0) {
                r.gapToLeader = c.bestLap - leader.bestLap;
                if (k > 0 && s.cars[list[k - 1]].bestLap > 0) r.interval = c.bestLap - s.cars[list[k - 1]].bestLap;
            }
            rows.push_back(r);
            previous = k;
        }
    }
    return rows;
}

RadarResult computeRadar(const Snapshot& s, double rangeM, double carLengthM, double carWidthM, double aheadS) {
    RadarResult out;
    const Car* me = s.playerCar();
    if (!me) return out;
    // TinyPedal's rotation: offset the player's heading by pi so "ahead" comes out as negative y.
    const double offset = me->yaw - 3.14159265358979;
    const double sn = std::sin(offset), cs = std::cos(offset);
    for (int i = 0; i < static_cast<int>(s.cars.size()); ++i) {
        if (i == s.playerIndex) continue;
        const Car& c = s.cars[i];
        if (c.inGarage) continue;
        const double dx = c.worldX - me->worldX + (c.velX - me->velX) * aheadS;
        const double dy = c.worldY - me->worldY + (c.velY - me->velY) * aheadS;
        const double distance = std::hypot(dx, dy);
        out.nearest = std::min(out.nearest, distance);
        if (distance > rangeM * 1.5) continue;
        RadarCar r;
        r.car = i;
        r.x = cs * dx - sn * dy;
        r.y = cs * dy + sn * dx;
        r.heading = c.yaw - me->yaw;
        r.distance = distance;
        if (std::fabs(r.x) > rangeM || std::fabs(r.y) > rangeM) continue;
        out.cars.push_back(r);

        // Alongside: overlapping lengthwise, within a couple of car widths sideways.
        if (std::fabs(r.y) < carLengthM && std::fabs(r.x) < carWidthM * 3.5) {
            const float closeness = static_cast<float>(std::clamp(1.0 - (std::fabs(r.x) - carWidthM) / (carWidthM * 2.5), 0.0, 1.0));
            if (r.x < 0) {
                out.leftOverlap = true;
                out.leftCloseness = std::max(out.leftCloseness, closeness);
            } else {
                out.rightOverlap = true;
                out.rightCloseness = std::max(out.rightCloseness, closeness);
            }
        }
    }
    std::sort(out.cars.begin(), out.cars.end(), [](const auto& a, const auto& b) { return a.distance > b.distance; });
    return out;
}

std::wstring formatLapTime(double seconds, int decimals) {
    if (!(seconds > 0) || seconds > 359999) return L"-:--.---";
    wchar_t buf[48];
    const int minutes = static_cast<int>(seconds / 60);
    const double rest = seconds - minutes * 60.0;
    if (minutes > 0) {
        swprintf(buf, 48, L"%d:%0*.*f", minutes, decimals + 3, decimals, rest);
    } else {
        swprintf(buf, 48, L"%.*f", decimals, rest);
    }
    return buf;
}

std::wstring formatDelta(double seconds, int decimals) {
    wchar_t buf[32];
    const double clamped = std::clamp(seconds, -99.999, 99.999);
    swprintf(buf, 32, L"%+.*f", decimals, clamped);
    return buf;
}

std::wstring widen(const std::string& utf8) {
    std::wstring out;
    size_t i = 0;
    while (i < utf8.size()) {
        const auto c = static_cast<unsigned char>(utf8[i]);
        uint32_t cp = c;
        int extra = 0;
        if (c >= 0xF0) {
            cp = c & 0x07;
            extra = 3;
        } else if (c >= 0xE0) {
            cp = c & 0x0F;
            extra = 2;
        } else if (c >= 0xC0) {
            cp = c & 0x1F;
            extra = 1;
        }
        for (int k = 1; k <= extra && i + k < utf8.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        i += extra + 1;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(static_cast<wchar_t>(cp));
        }
    }
    return out;
}

std::wstring displayName(const std::string& utf8, bool shorten) {
    std::wstring name = widen(utf8);
    if (!shorten) return name;
    const size_t space = name.find(L' ');
    if (space == std::wstring::npos || space == 0) return name;
    return name.substr(0, 1) + L". " + name.substr(space + 1);
}

}  // namespace pd::sim
