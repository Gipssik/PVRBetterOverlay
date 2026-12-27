// The racing widgets that come with the overlay, modeled on TinyPedal's (GPL-3.0,
// https://github.com/TinyPedal/TinyPedal): delta, lap times, relative, standings, fuel, tyres, inputs,
// gear / revs and the proximity radar. Each one only draws; the numbers come from sim/simcalc and the
// trackers, so they're the same in VR and in previews.

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <deque>
#include <map>

#include "sim/damage.h"
#include "sim/simcalc.h"
#include "widgets/kit.h"

namespace pd::widgets {

namespace {
using sim::formatDelta;
using sim::formatLapTime;
namespace c = colors;

constexpr double kPi = 3.14159265358979;

using kit::fmt;
using kit::full;
using kit::pick;
using kit::px;
using kit::row;

// What each theme shows: Minimal the main number(s) and no heading; Large the main numbers and what they mean,
// big; Standard the usual details; Detailed everything there is, packed tighter.

int opt(const std::vector<int>& o, size_t i, int fallback) { return i < o.size() ? o[i] : fallback; }

// ---- Delta -----------------------------------------------------------------------------------------------

class DeltaWidget : public Widget {
public:
    DeltaWidget() {
        m_info = {"delta", L"Delta", L"Time against your best lap here, with a gain / loss bar", 620, 230, 0.26f,
                  0, -0.06f, 0.85f, true, 30, {{"scale", L"Bar scale", {L"±1 s", L"±2 s", L"±5 s"}, 1}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        const float k = kit::scale(m);
        width = px(pick(style, 620.0f, 560.0f, 700.0f, 400.0f));
        height = px(m.top() + m.big * 1.15f * 1.25f + (m.detail >= Detail::Essential ? 30 * k : 0) +
                    (m.detail == Detail::Full ? m.label * 1.2f : 0) + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = ctx.derived;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        cv.plate(full(cv));
        std::wstring note;
        if (cv.shows(Detail::Normal)) note = d.bestLap > 0 ? L"Best " + formatLapTime(d.bestLap) : L"No best lap yet";
        if (cv.shows(Detail::Full) && d.estimatedLap > 0) note += L"  ·  Est. " + formatLapTime(d.estimatedLap);
        cv.title(L"DELTA", note, c::kDim, Font::Number);
        const float size = m.big * 1.15f, top = m.top();
        const D2D1_RECT_F big{m.pad, top, cv.width() - m.pad, top + size * 1.25f};
        if (!d.deltaValid) {
            cv.text(L"-.---", big, size, c::kFaint, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            return;
        }
        const bool faster = d.delta < 0;
        const Rgba tone = faster ? c::kGood : c::kBad;
        cv.text(formatDelta(d.delta), big, size, tone, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!cv.shows(Detail::Essential)) return;
        // Gaining (left, green) or losing (right, red), around the middle.
        const float scales[] = {1, 2, 5};
        const float scale = scales[std::clamp(ctx.option(0), 0, 2)];
        const float mid = cv.width() / 2, half = cv.width() / 2 - m.pad, y = big.bottom + 10 * k, h = 8 * k;
        cv.fill({mid - half, y, mid + half, y + h}, {1, 1, 1, 0.08f}, h / 2);
        const float f = std::clamp(static_cast<float>(d.delta) / scale, -1.0f, 1.0f) * half;
        if (f < 0) cv.fill({mid + f, y, mid, y + h}, tone, h / 2);
        if (f > 0) cv.fill({mid, y, mid + f, y + h}, tone, h / 2);
        cv.fill({mid - 1, y - 7 * k, mid + 1, y + h + 7 * k}, c::kText);
        if (cv.shows(Detail::Full)) {
            // The bar's ends.
            const D2D1_RECT_F r{m.pad, y + h + 4 * k, cv.width() - m.pad, y + h + 4 * k + m.label * 1.2f};
            cv.text(fmt(L"−%.0f s", scale), r, m.label * 0.85f, c::kFaint, Align::Left, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            cv.text(fmt(L"+%.0f s", scale), r, m.label * 0.85f, c::kFaint, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
    WidgetInfo m_info;
};

// ---- Lap times -------------------------------------------------------------------------------------------

class LapTimesWidget : public Widget {
public:
    LapTimesWidget() {
        m_info = {"laptimes", L"Lap times", L"Current, last and your best lap, the session's fastest, and an estimate", 520,
                  340, 0.2f, -0.36f, -0.1f, 0.8f, true, 10, {{"fastest", L"Fastest of", {L"Your class", L"Everyone"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 520.0f, 500.0f, 600.0f, 380.0f));
        height = px(m.top() + shown(m).size() * m.rowH + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = ctx.derived;
        const auto& p = ctx.snapshot.player;
        const Metrics& m = cv.metrics();
        cv.plate(full(cv));
        cv.title(L"LAP TIMES", p.lapInvalid ? L"INVALID" : L"", c::kBad);
        const auto& s = ctx.snapshot;
        // The session's fastest lap: in your class (multiclass) or of everyone.
        const sim::Car* me = s.playerCar();
        const bool everyone = ctx.option(0) == 1;
        int fastest = -1;
        for (int i = 0; i < static_cast<int>(s.cars.size()); ++i) {
            const sim::Car& car = s.cars[i];
            if (car.bestLap <= 0 || (!everyone && me && car.carClass != me->carClass)) continue;
            if (fastest < 0 || car.bestLap < s.cars[fastest].bestLap) fastest = i;
        }
        const double fastestTime = fastest >= 0 ? s.cars[fastest].bestLap : 0;
        const bool mineIsFastest = fastest >= 0 && fastest == s.playerIndex;

        const double myBest = d.bestLap > 0 ? d.bestLap : d.sessionBest;
        const bool lastIsBest = d.lastLap > 0 && std::fabs(d.lastLap - myBest) < 1e-3;
        const Rgba estColor = !d.deltaValid ? c::kText : d.delta < 0 ? c::kGood : c::kBad;
        const bool gapKnown = d.lastLap > 0 && myBest > 0;
        const double lastGap = gapKnown ? d.lastLap - myBest : 0;
        struct Row {
            const wchar_t* label;
            std::wstring value;
            Rgba color;
        };
        const Row rows[] = {
            {L"Current", formatLapTime(p.currentLapTime), p.currentLapTime <= 0 ? c::kFaint : p.lapInvalid ? c::kBad : c::kText},
            {L"Last", formatLapTime(d.lastLap), d.lastLap <= 0 ? c::kFaint : !d.lastLapValid ? c::kBad : lastIsBest ? c::kPurple : c::kText},
            {L"Best", formatLapTime(myBest), myBest <= 0 ? c::kFaint : mineIsFastest ? c::kPurple : c::kGood},
            {L"Fastest", formatLapTime(fastestTime), fastestTime <= 0 ? c::kFaint : c::kPurple},
            {L"Estimated", formatLapTime(d.estimatedLap), d.estimatedLap <= 0 ? c::kFaint : estColor},
            {L"Last vs best", gapKnown ? formatDelta(lastGap) : L"-", !gapKnown ? c::kFaint : lastGap > 0.0005 ? c::kBad : c::kGood},
        };
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        const float valueLeft = x1 - m.value * 1.15f * 5.2f;
        float y = m.top();
        for (const int i : shown(m)) {
            const Row& r = rows[i];
            cv.text(r.label, {x0, y, valueLeft, y + m.rowH}, m.label, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            if (i == 3 && fastest >= 0 && cv.shows(Detail::Normal)) {
                // Whose it is, between the label and the time.
                const float nx = x0 + cv.measure(r.label, m.label, Font::Label, DWRITE_FONT_WEIGHT_NORMAL) + m.label * 0.6f;
                cv.text(mineIsFastest ? L"You" : sim::displayName(s.cars[fastest].driver, true), {nx, y, valueLeft, y + m.rowH},
                        m.label * 0.85f, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            }
            cv.text(r.value, {valueLeft, y, x1, y + m.rowH}, m.value * 1.15f, r.color, Align::Right, Font::Number,
                    DWRITE_FONT_WEIGHT_NORMAL);
            y += m.rowH;
        }
    }

private:
    // Minimal: last and best; Large: and the current lap; Standard: and the fastest and an estimate; Detailed:
    // and the last lap against your best.
    static std::vector<int> shown(const Metrics& m) {
        switch (m.detail) {
            case Detail::Bare: return {1, 2};
            case Detail::Essential: return {0, 1, 2};
            case Detail::Normal: return {0, 1, 2, 3, 4};
            default: return {0, 1, 2, 3, 4, 5};
        }
    }
    WidgetInfo m_info;
};

// ---- Relative --------------------------------------------------------------------------------------------

// Place in class, behind a thin strip in the class color.
void placeCell(Canvas& cv, const sim::Car& car, float x, float y, float h) {
    const Metrics& m = cv.metrics();
    const float k = kit::scale(m);
    cv.fill({x, y + h * 0.2f, x + 4 * k, y + h * 0.8f}, classColor(car.carClass));
    wchar_t buf[16];
    swprintf(buf, 16, L"%d", car.classPlace);
    cv.text(buf, {x + 8 * k, y, x + h * 1.25f, y + h}, m.value * 0.93f, c::kText, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
}

class RelativeWidget : public Widget {
public:
    RelativeWidget() {
        m_info = {"relative", L"Relative", L"Cars nearest on track: - ahead of you, + behind, laps up / down", 900, 600,
                  0.32f, 0.42f, -0.02f, 0.8f, true, 10,
                  {{"rows", L"Cars", {L"2 + 2", L"3 + 3", L"4 + 4"}, 1}, {"names", L"Names", {L"Full", L"Short"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        const int each = 2 + std::clamp(opt(options, 0, 1), 0, 2);
        width = px(pick(style, 900.0f, 860.0f, 960.0f, 600.0f));
        height = px(m.top() + (2 * each + 1) * m.rowH + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& s = ctx.snapshot;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m), rowH = m.rowH;
        const int each = 2 + std::clamp(ctx.option(0), 0, 2);
        const bool shortNames = ctx.option(1) == 1;
        const auto rows = sim::computeRelative(s, each, each);
        cv.plate(full(cv));
        cv.title(L"RELATIVE");
        const float top = m.top(), left = m.pad, right = cv.width() - m.pad;
        // Columns from the right: the gap; laps up / down (Standard on); the car's last lap (Detailed).
        const float gapX = right - m.value * 4.6f;
        const float lapsX = cv.shows(Detail::Normal) ? gapX - m.value * 2.8f : gapX;
        const float lastX = cv.shows(Detail::Full) ? lapsX - m.value * 0.9f * 5.0f : lapsX;
        // Pad so the player sits in the middle row even with few cars around.
        int aheadCount = 0;
        for (const auto& r : rows) aheadCount += r.gap > 0 ? 1 : 0;
        float y = top + (each - aheadCount) * rowH;
        for (const auto& r : rows) {
            const sim::Car& car = s.cars[r.car];
            const bool me = r.car == s.playerIndex;
            if (me) cv.fill({left - 8 * k, y + 3 * k, right + 8 * k, y + rowH - 3 * k}, cv.accent().withAlpha(0.18f), 6);
            placeCell(cv, car, left, y, rowH);
            // Cars laps ahead of you in red, lapped cars in blue, as in the game.
            const Rgba tone = me ? c::kText : r.lapDiff > 0 ? c::kBad : r.lapDiff < 0 ? c::kCool : c::kText;
            float nameRight = lastX - 10 * k;
            if (car.inPits) {
                const float tw = m.label * 2.4f;
                kit::tag(cv, L"PIT", {nameRight - tw, y + rowH * 0.25f, nameRight, y + rowH * 0.75f}, c::kWarn);
                nameRight -= tw + 12 * k;
            }
            cv.text(sim::displayName(car.driver, shortNames), {left + rowH * 1.25f + 14 * k, y, nameRight, y + rowH}, m.value * 0.93f,
                    tone, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            if (cv.shows(Detail::Full)) {
                cv.text(car.lastLap > 0 ? formatLapTime(car.lastLap) : L"", {lastX, y, lapsX - 6 * k, y + rowH}, m.value * 0.8f, c::kDim,
                        Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            }
            if (cv.shows(Detail::Normal) && !me && r.lapDiff != 0) {
                cv.text((r.lapDiff > 0 ? L"+" : L"") + std::to_wstring(r.lapDiff) + L"L", {lapsX, y, gapX, y + rowH}, m.value * 0.75f,
                        tone.withAlpha(0.8f), Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            }
            // Signed like the game's relative: - for cars ahead, + behind. Always white: the name carries the color.
            if (!me) {
                cv.text(fmt(L"%+.1f", -r.gap), {gapX, y, right, y + rowH}, m.value, c::kText, Align::Right, Font::Number,
                        DWRITE_FONT_WEIGHT_NORMAL);
            }
            y += rowH;
        }
        if (rows.empty()) {
            cv.text(L"Waiting for the session", {left, top, right, top + rowH}, m.label, c::kDim, Align::Left, Font::Label,
                    DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
    WidgetInfo m_info;
};

// ---- Standings -------------------------------------------------------------------------------------------

class StandingsWidget : public Widget {
public:
    StandingsWidget() {
        m_info = {"standings", L"Standings", L"Positions by class: your class in full, the others' leaders", 900, 1000,
                  0.32f, -0.46f, 0.2f, 0.85f, true, 4,
                  {{"rows", L"Your class", {L"7", L"9", L"12"}, 1},
                   {"others", L"Other classes", {L"Hide", L"1", L"2", L"3"}, 2},
                   {"names", L"Names", {L"Full", L"Short"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    // As tall as the most it can show: your class, and up to three more classes; the panel ends under the last row.
    void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        const int rowsOptions[] = {7, 9, 12};
        const int mine = rowsOptions[std::clamp(opt(options, 0, 1), 0, 2)];
        const int others = std::clamp(opt(options, 1, 2), 0, 3);
        const L l = lay(m);
        width = px(pick(style, 900.0f, 860.0f, 960.0f, 600.0f));
        height = px(m.top() + (mine + 3 * others) * l.rowH + (others > 0 ? 4 : 1) * l.headerH + 2 * l.gapH + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& s = ctx.snapshot;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        const L l = lay(m);
        const int rowsOptions[] = {7, 9, 12};
        sim::StandingsOptions o;
        o.playerClassRows = rowsOptions[std::clamp(ctx.option(0), 0, 2)];
        o.otherClassRows = std::clamp(ctx.option(1), 0, 3);
        const bool shortNames = ctx.option(2) == 1;
        const auto rows = sim::computeStandings(s, o);
        const float top = m.top();
        float height = top + kit::tail(m);
        for (const auto& r : rows) height += (r.car < 0 ? l.gapH : l.rowH) + (r.classHeader ? l.headerH : 0);
        height = std::min(height, cv.height());
        cv.plate({0, 0, cv.width(), height});
        cv.title(s.session.isRace() ? L"STANDINGS" : L"BEST LAPS");

        const float left = m.pad, right = cv.width() - m.pad;
        // Columns from the right: the gap; your best lap (Standard on); pit stops (Detailed).
        const float gapX = right - m.value * 0.93f * 5.0f;
        const float bestX = cv.shows(Detail::Normal) ? gapX - m.value * 0.85f * 5.8f : gapX;
        const float stopsX = cv.shows(Detail::Full) ? bestX - m.label * 4.4f : bestX;
        const float size = m.value * 0.88f;
        float y = top;
        for (const auto& r : rows) {
            if (y + l.rowH > cv.height() - kit::tail(m)) break;
            if (r.car < 0) {
                cv.text(L"⋯", {left, y, right, y + l.gapH}, m.label * 0.9f, c::kFaint, Align::Center);
                y += l.gapH;
                continue;
            }
            const sim::Car& car = s.cars[r.car];
            if (r.classHeader) {
                const Rgba cls = classColor(car.carClass);
                const float mid = y + l.headerH / 2;
                cv.fill({left, mid - 2 * k, left + 18 * k, mid + 4 * k}, cls);
                cv.text(sim::widen(car.carClass), {left + 28 * k, y + 4 * k, right, y + l.headerH}, m.label * 0.92f, cls, Align::Left,
                        Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
                cv.separator(left + 200 * k, right, mid + 3 * k, 0.10f);
                y += l.headerH;
            }
            const bool me = r.car == s.playerIndex;
            if (me) cv.fill({left - 8 * k, y + 3 * k, right + 8 * k, y + l.rowH - 3 * k}, cv.accent().withAlpha(0.18f), 6);
            wchar_t pos[16];
            swprintf(pos, 16, L"%d", car.classPlace);
            cv.text(pos, {left, y, left + l.rowH * 1.2f, y + l.rowH}, size, c::kText, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            float nameRight = stopsX - 10 * k;
            if (car.inPits) {
                const float tw = m.label * 2.4f;
                kit::tag(cv, L"PIT", {nameRight - tw, y + l.rowH * 0.25f, nameRight, y + l.rowH * 0.75f}, c::kWarn);
                nameRight -= tw + 12 * k;
            }
            cv.text(sim::displayName(car.driver, shortNames), {left + l.rowH * 1.2f + 14 * k, y, nameRight, y + l.rowH}, size, c::kText,
                    Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            if (cv.shows(Detail::Full) && car.pitStops > 0) {
                cv.text(std::to_wstring(car.pitStops) + (car.pitStops == 1 ? L" stop" : L" stops"), {stopsX, y, bestX - 6 * k, y + l.rowH},
                        m.label * 0.85f, c::kDim, Align::Right, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            }
            if (cv.shows(Detail::Normal)) {
                cv.text(formatLapTime(car.bestLap), {bestX, y, gapX - 10 * k, y + l.rowH}, m.value * 0.8f,
                        car.bestLap > 0 ? c::kDim : c::kFaint, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            }
            std::wstring gap;
            if (car.classPlace == 1) {
                gap = s.session.isRace() ? L"Leader" : L"";
            } else if (r.lapsToLeader > 0) {
                gap = L"+" + std::to_wstring(r.lapsToLeader) + L" L";
            } else if (r.gapToLeader > 0) {
                gap = fmt(L"+%.1f", r.gapToLeader);
            }
            // Not racing: the best lap is what counts, shown in the gap's place in the laconic themes.
            if (!s.session.isRace() && !cv.shows(Detail::Normal)) gap = car.bestLap > 0 ? formatLapTime(car.bestLap) : L"";
            cv.text(gap, {gapX, y, right, y + l.rowH}, size, me ? c::kText : c::kDim, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            y += l.rowH;
        }
        if (rows.empty()) {
            cv.text(L"Waiting for the session", {left, top, right, top + l.rowH}, m.label, c::kDim, Align::Left, Font::Label,
                    DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
    struct L {
        float rowH, headerH, gapH;
    };
    static L lay(const Metrics& m) { return {m.rowH * 0.92f, m.rowH * 0.88f, m.rowH * 0.48f}; }
    WidgetInfo m_info;
};

// ---- Fuel / energy ---------------------------------------------------------------------------------------

class FuelWidget : public Widget {
public:
    FuelWidget() {
        m_info = {"fuel", L"Fuel", L"Fuel and virtual energy: per lap, laps left, what's needed to finish", 640, 360, 0.24f,
                  0.38f, -0.32f, 0.75f, true, 5, {}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 640.0f, 600.0f, 720.0f, 440.0f));
        height = px(m.top() + bigHeight(m) + 16 * kit::scale(m) + rows(m) * m.rowH * 1.1f + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = ctx.derived;
        const Metrics& m = cv.metrics();
        cv.plate(full(cv));
        const bool energy = d.energy.valid && d.energy.remaining > 0;
        const float split = energy ? cv.width() / 2 : cv.width() - m.pad;
        const float gap = 14 * kit::scale(m);
        column(cv, L"FUEL", d.fuel, false, m.pad, energy ? split - gap : split);
        if (energy) column(cv, L"ENERGY", d.energy, true, split + gap, cv.width() - m.pad);
    }

private:
    static float bigHeight(const Metrics& m) { return m.big * 0.78f * 1.2f; }
    // Minimal: laps left; Large: and what's needed to finish; Standard: and per lap; Detailed: and the last lap.
    static int rows(const Metrics& m) {
        switch (m.detail) {
            case Detail::Bare: return 1;
            case Detail::Essential: return 2;
            case Detail::Normal: return 3;
            default: return 4;
        }
    }
    static void column(Canvas& cv, const wchar_t* name, const sim::Derived::Usage& u, bool fraction, float x0, float x1) {
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        if (m.headH > 0) cv.heading(name, {x0, m.headTop, x1, m.headTop + m.headH});
        auto amount = [&](double v) { return fraction ? fmt(L"%.1f%%", v * 100) : fmt(L"%.1f", v); };
        const bool low = u.valid && u.perLap > 0 && u.lapsLeft < 2;
        float y = m.top();
        const float size = m.big * 0.78f;
        cv.text(u.valid ? amount(u.remaining) : L"-", {x0, y, x1, y + bigHeight(m)}, size, low ? c::kBad : c::kText, Align::Left,
                Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!fraction) cv.text(L"L", {x0, y, x1, y + bigHeight(m)}, m.label * 1.1f, c::kDim, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        y += bigHeight(m);
        cv.bar({x0, y + 4 * k, x1, y + 10 * k}, u.capacity > 0 ? u.remaining / u.capacity : 0, low ? c::kBad : cv.accent(), false, 3 * k);
        y += 16 * k;
        struct Row {
            const wchar_t* label;
            std::wstring value;
            Rgba color;
        };
        const bool known = u.valid && u.perLap > 0;
        Row perLap{L"Per lap", known ? amount(u.perLap) : L"-", c::kText};
        Row lastLap{L"Last lap", u.valid && u.lastLap > 0 ? amount(u.lastLap) : L"-", c::kText};
        Row lapsLeft{L"Laps left", known ? fmt(L"%.1f", u.lapsLeft) : L"-", low ? c::kBad : c::kText};
        Row finish{L"To finish", L"-", c::kText};
        if (u.toFinishValid) {
            finish = u.toFinish > 0 ? Row{L"Add", amount(u.toFinish), c::kWarn} : Row{L"Spare", amount(-u.toFinish), c::kGood};
        }
        std::vector<Row> list;
        switch (m.detail) {
            case Detail::Bare: list = {lapsLeft}; break;
            case Detail::Essential: list = {lapsLeft, finish}; break;
            case Detail::Normal: list = {perLap, lapsLeft, finish}; break;
            default: list = {perLap, lastLap, lapsLeft, finish}; break;
        }
        for (const auto& r : list) {
            row(cv, r.label, r.value, x0, x1, y, r.color, 1.05f, m.rowH * 1.1f);
            y += m.rowH * 1.1f;
        }
    }

    WidgetInfo m_info;
};

// ---- Tyres -----------------------------------------------------------------------------------------------

class TyresWidget : public Widget {
public:
    TyresWidget() {
        m_info = {"tyres", L"Tyres", L"Tyre temperatures (left / middle / right), pressures, wear and brakes", 620, 540, 0.22f,
                  -0.4f, -0.34f, 0.72f, true, 5,
                  {{"pressure", L"Pressure", {L"kPa", L"psi", L"bar"}, 0}, {"temp", L"Temperature", {L"°C", L"°F"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        const L l = lay(m);
        width = px(m.detail == Detail::Bare ? 2 * m.pad + 2 * l.tyreW + l.gap : pick(style, 620.0f, 580.0f, 780.0f, 440.0f));
        height = px(m.top() + 2 * l.blockH + l.gap + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        const Metrics& m = cv.metrics();
        const L l = lay(m);
        cv.plate(full(cv));
        std::wstring compound = sim::widen(p.frontCompound);
        if (p.rearCompound != p.frontCompound && !p.rearCompound.empty()) compound += L" / " + sim::widen(p.rearCompound);
        cv.title(L"TYRES", compound, c::kDim);
        const float w = (cv.width() - 2 * m.pad - l.gap) / 2;
        for (int i = 0; i < 4; ++i) {
            const float x = m.pad + (i % 2) * (w + l.gap), y = m.top() + (i / 2) * (l.blockH + l.gap);
            wheel(cv, l, p.wheels[i], {x, y, x + w, y + l.blockH}, i % 2 == 1, ctx.option(0), ctx.option(1) == 1);
        }
    }

private:
    struct L {
        float k, tyreW, tyreH, blockH, gap;
    };
    static L lay(const Metrics& m) {
        L l{};
        l.k = kit::scale(m);
        l.tyreW = 126 * l.k;
        l.tyreH = 144 * l.k;
        l.gap = 20 * l.k;
        // Wear under the tyre from Standard on.
        l.blockH = l.tyreH + (m.detail >= Detail::Normal ? 62 * l.k : 0);
        return l;
    }

    static void wheel(Canvas& cv, const L& l, const sim::Wheel& wh, const D2D1_RECT_F& r, bool right, int pressureUnit, bool fahrenheit) {
        const Metrics& m = cv.metrics();
        const float k = l.k;
        auto temp = [&](float celsius) { return fmt(L"%.0f°", fahrenheit ? celsius * 9 / 5 + 32 : celsius); };
        // The tyre: three columns (as the game orders them) colored by temperature.
        const float tw = l.tyreW, tx = right ? r.right - tw : r.left;
        const float colW = tw / 3;
        const Rgba ink{0.04f, 0.05f, 0.06f, 1};
        float avg = 0;
        for (int i = 0; i < 3; ++i) {
            const Rgba col = wh.flat || wh.detached ? c::kFaint : temperatureColor(wh.surfaceC[i], wh.optimalC);
            const D2D1_RECT_F cr{tx + i * colW + 1.5f, r.top, tx + (i + 1) * colW - 1.5f, r.top + l.tyreH};
            cv.fill(cr, col.withAlpha(0.8f), 6);
            avg += wh.surfaceC[i] / 3;
            // Detailed: each column's own temperature.
            if (cv.shows(Detail::Full)) {
                cv.text(fmt(L"%.0f", fahrenheit ? wh.surfaceC[i] * 9 / 5 + 32 : wh.surfaceC[i]), cr, colW * 0.5f, ink, Align::Center,
                        Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            }
        }
        if (!cv.shows(Detail::Full)) {
            cv.text(temp(avg), {tx, r.top, tx + tw, r.top + l.tyreH}, 30 * k, ink, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        }
        if (cv.shows(Detail::Normal)) {
            // Wear under the tyre.
            const float y = r.top + l.tyreH + 12 * k;
            cv.bar({tx, y, tx + tw, y + 6 * k}, wh.wear, wh.wear < 0.3f ? c::kBad : wh.wear < 0.6f ? c::kWarn : c::kGood, false, 3 * k);
            cv.text(fmt(L"%.0f%%", wh.wear * 100), {tx, y + 10 * k, tx + tw, y + 46 * k}, m.label * 0.92f, c::kDim, Align::Center,
                    Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        }
        if (m.detail == Detail::Bare) return;
        // Pressure, and from Standard on the brake temperature, beside it.
        const float ix0 = right ? r.left : r.left + tw + 14 * k, ix1 = right ? r.right - tw - 14 * k : r.right;
        const Align a = right ? Align::Right : Align::Left;
        std::wstring pressure;
        switch (pressureUnit) {
            case 1: pressure = fmt(L"%.1f", wh.pressureKpa * 0.1450377); break;
            case 2: pressure = fmt(L"%.2f", wh.pressureKpa / 100.0); break;
            default: pressure = fmt(L"%.1f", wh.pressureKpa); break;
        }
        const wchar_t* units[] = {L"kPa", L"psi", L"bar"};
        const float ps = m.value * 1.1f;
        cv.text(pressure, {ix0, r.top + 4 * k, ix1, r.top + 4 * k + ps * 1.4f}, ps, c::kText, a, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        cv.text(units[std::clamp(pressureUnit, 0, 2)], {ix0, r.top + 4 * k + ps * 1.4f, ix1, r.top + 4 * k + ps * 1.4f + m.label * 1.2f},
                m.label * 0.85f, c::kDim, a, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        if (!cv.shows(Detail::Normal)) return;
        const float by = r.top + 108 * k;
        cv.text(L"Brake", {ix0, by, ix1, by + 28 * k}, m.label * 0.85f, c::kDim, a, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        const Rgba brake = wh.brakeC > 900 ? c::kBad : wh.brakeC > 700 ? c::kWarn : wh.brakeC < 200 ? c::kCool : c::kText;
        cv.text(temp(wh.brakeC), {ix0, by + 26 * k, ix1, by + 70 * k}, m.value, brake, a, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
    }

    WidgetInfo m_info;
};

// ---- Inputs ----------------------------------------------------------------------------------------------

class InputsWidget : public Widget {
public:
    InputsWidget() {
        m_info = {"inputs", L"Inputs", L"Pedals as bars or a trace over time, steering as a bar or a wheel", 440, 360, 0.16f,
                  0.22f, -0.36f, 0.7f, true, 60,
                  {{"pedals", L"Pedals", {L"Bars", L"Graph"}, 0},
                   {"steering", L"Steering", {L"Bar", L"Wheel", L"Hide"}, 0},
                   {"clutch", L"Clutch", {L"Show", L"Hide"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const override {
        const bool graph = opt(options, 0, 0) == 1;
        const int steering = std::clamp(opt(options, 1, 0), 0, 2);
        static constexpr int kSizes[2][3][2] = {{{440, 360}, {640, 300}, {320, 300}},  // bars: bar, wheel, hidden
                                                {{720, 330}, {860, 280}, {640, 260}}}; // graph
        const auto& s = kSizes[graph ? 1 : 0][steering];
        const float f = factor(style);
        width = px(s[0] * f);
        height = px(s[1] * f);
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        const Metrics& m = cv.metrics();
        const float f = factor(cv.style());
        const bool graph = ctx.option(0) == 1;
        const int steering = std::clamp(ctx.option(1), 0, 2);
        const bool clutch = ctx.option(2) == 0;
        record(ctx);
        cv.plate(full(cv));
        const float w = cv.width(), h = cv.height(), pad = m.pad;
        // The pedals take what the steering leaves.
        D2D1_RECT_F pedals{pad, pad, w - pad, h - pad};
        if (steering == 0) pedals.bottom = h - pad - 44 * f;
        if (steering == 1) pedals.right = w - pad - (h - 2 * pad) - 24 * f;
        if (graph) {
            drawGraph(cv, pedals, clutch, ctx.now, f);
        } else {
            drawBars(cv, pedals, p, clutch, f);
        }
        if (steering == 0) steerBar(cv, {pad, h - pad - 12 * f, w - pad, h - pad}, p.steering);
        if (steering == 1) {
            const float size = h - 2 * pad;
            wheel(cv, {w - pad - size / 2, h / 2}, size / 2, p);
        }
    }

private:
    struct Sample {
        double t;
        float throttle, brake, clutch, rawThrottle, rawBrake;
    };
    static constexpr double kWindow = 5;  // seconds of trace

    // Everything is drawn, the theme only scales it.
    static float factor(Style style) { return pick(style, 1.0f, 0.85f, 1.25f, 0.72f); }

    void record(const DrawContext& ctx) {
        const auto& p = ctx.snapshot.player;
        if (!m_history.empty() && (ctx.now < m_history.back().t || ctx.now - m_history.back().t > 1.0)) m_history.clear();
        if (m_history.empty() || ctx.now > m_history.back().t) {
            m_history.push_back({ctx.now, p.throttle, p.brake, p.clutch, p.rawThrottle, p.rawBrake});
        }
        while (!m_history.empty() && m_history.front().t < ctx.now - kWindow - 0.2) m_history.pop_front();
    }

    // Faint: where your foot is; solid: what reaches the car after the aids (ABS, TC, the pit limiter).
    static void pedalBar(Canvas& cv, const D2D1_RECT_F& r, float value, float raw, const Rgba& color) {
        cv.fill(r, {1, 1, 1, 0.07f}, 3);
        const float hgt = r.bottom - r.top;
        auto top = [&](float v) { return r.bottom - hgt * std::clamp(std::isfinite(v) ? v : 0.0f, 0.0f, 1.0f); };
        if (raw > value + 0.01f) cv.fill({r.left, top(raw), r.right, r.bottom}, color.withAlpha(0.32f), 3);
        if (value > 0.005f) cv.fill({r.left, top(value), r.right, r.bottom}, color, 3);
    }

    void drawBars(Canvas& cv, const D2D1_RECT_F& area, const sim::Player& p, bool clutch, float f) const {
        struct Pedal {
            float value, raw;
            Rgba color;
            const wchar_t* label;
            bool limiter;
        };
        std::vector<Pedal> pedals;
        if (clutch) pedals.push_back({p.clutch, p.rawClutch, c::kCool, L"C", false});
        pedals.push_back({p.brake, p.rawBrake, c::kBad, L"B", false});
        pedals.push_back({p.throttle, p.rawThrottle, c::kGood, L"T", p.limiter});
        // Minimal leaves the letters out.
        const bool labels = cv.shows(Detail::Essential);
        const float n = static_cast<float>(pedals.size());
        const float gap = 22 * f, bw = std::min(52.0f * f, (area.right - area.left - gap * (n - 1)) / n);
        float x = (area.left + area.right - (n * bw + (n - 1) * gap)) / 2;
        const float top = area.top + 4 * f, bottom = area.bottom - (labels ? 30 * f : 0);
        for (const auto& pd : pedals) {
            pedalBar(cv, {x, top, x + bw, bottom}, pd.value, pd.raw, pd.color);
            if (labels) {
                cv.text(pd.label, {x - 10, bottom + 4 * f, x + bw + 10, area.bottom}, 20 * f, c::kDim, Align::Center, Font::Label,
                        DWRITE_FONT_WEIGHT_SEMI_BOLD);
            }
            if (pd.limiter) kit::tag(cv, L"LIM", {x - 6 * f, top + 6 * f, x + bw + 6 * f, top + 30 * f}, c::kWarn);
            x += bw + gap;
        }
    }

    void drawGraph(Canvas& cv, const D2D1_RECT_F& area, bool clutch, double now, float f) const {
        const float h = area.bottom - area.top, w = area.right - area.left;
        for (float k : {0.0f, 0.5f, 1.0f}) {
            const float y = area.bottom - h * k;
            cv.line({area.left, y}, {area.right, y}, {1, 1, 1, k == 0.5f ? 0.06f : 0.10f}, 1);
        }
        if (m_history.size() < 2) return;
        auto trace = [&](float Sample::*field, const Rgba& color, float width) {
            std::vector<D2D1_POINT_2F> pts;
            pts.reserve(m_history.size());
            for (const auto& s : m_history) {
                const float x = area.right - static_cast<float>((now - s.t) / kWindow) * w;
                if (x < area.left - 2) continue;
                const float v = std::clamp(std::isfinite(s.*field) ? s.*field : 0.0f, 0.0f, 1.0f);
                pts.push_back({std::max(x, area.left), area.bottom - v * h});
            }
            cv.polyline(pts, color, width * f);
        };
        // Your foot (faint), then what the car gets (solid).
        trace(&Sample::rawBrake, c::kBad.withAlpha(0.35f), 2);
        trace(&Sample::rawThrottle, c::kGood.withAlpha(0.35f), 2);
        if (clutch) trace(&Sample::clutch, c::kCool, 2.5f);
        trace(&Sample::brake, c::kBad, 3);
        trace(&Sample::throttle, c::kGood, 3);
    }

    static void steerBar(Canvas& cv, const D2D1_RECT_F& r, float steering) {
        const float mid = (r.left + r.right) / 2, half = (r.right - r.left) / 2, hgt = r.bottom - r.top;
        cv.fill(r, {1, 1, 1, 0.07f}, hgt / 2);
        const float k = std::clamp(std::isfinite(steering) ? steering : 0.0f, -1.0f, 1.0f) * half;
        if (k < 0) cv.fill({mid + k, r.top, mid, r.bottom}, cv.accent(), hgt / 2);
        if (k > 0) cv.fill({mid, r.top, mid + k, r.bottom}, cv.accent(), hgt / 2);
        cv.fill({mid - 1, r.top - hgt / 2, mid + 1, r.bottom + hgt / 2}, c::kText);
    }

    // A wheel turned as far as yours (the game's steering range), with the angle in the middle.
    static void wheel(Canvas& cv, D2D1_POINT_2F center, float radius, const sim::Player& p) {
        const float range = p.steeringRangeDeg > 1 ? p.steeringRangeDeg : 540.0f;
        const float steer = std::clamp(std::isfinite(p.steering) ? p.steering : 0.0f, -1.0f, 1.0f);
        const float degrees = steer * range / 2;
        const float rim = radius * 0.88f, thick = std::max(4.0f, radius * 0.11f);
        cv.ring(center, rim, {1, 1, 1, 0.75f}, thick);
        D2D1_MATRIX_3X2_F old;
        cv.d2d()->GetTransform(&old);
        cv.d2d()->SetTransform(D2D1::Matrix3x2F::Rotation(degrees, center) * old);
        const float inner = radius * 0.46f;
        const Rgba spoke{1, 1, 1, 0.55f};
        cv.ring(center, inner, spoke.withAlpha(0.6f), thick * 0.45f);
        cv.line({center.x - inner, center.y}, {center.x - rim + thick / 2, center.y}, spoke, thick * 0.7f);
        cv.line({center.x + inner, center.y}, {center.x + rim - thick / 2, center.y}, spoke, thick * 0.7f);
        cv.line({center.x, center.y + inner}, {center.x, center.y + rim - thick / 2}, spoke, thick * 0.7f);
        // The top mark, to see where center is.
        cv.fill({center.x - thick * 0.45f, center.y - rim - thick * 0.6f, center.x + thick * 0.45f, center.y - rim + thick * 0.6f},
                cv.accent(), 2);
        cv.d2d()->SetTransform(old);
        if (cv.shows(Detail::Essential)) {
            cv.text(fmt(L"%.0f°", degrees), {center.x - inner, center.y - inner * 0.5f, center.x + inner, center.y + inner * 0.5f},
                    radius * 0.24f, c::kText, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

    WidgetInfo m_info;
    std::deque<Sample> m_history;
};

// ---- Gear / revs -----------------------------------------------------------------------------------------

class GearWidget : public Widget {
public:
    GearWidget() {
        m_info = {"gear", L"Gear & revs", L"Shift lights, gear, speed, and TC / ABS / brake bias / motor map", 600, 340,
                  0.22f, 0, -0.3f, 0.75f, true, 45, {{"speed", L"Speed", {L"km/h", L"mph"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        const float k = kit::scale(m);
        width = px(pick(style, 600.0f, 560.0f, 680.0f, 400.0f));
        height = px(m.pad + 26 * k + gearSize(m) * 1.18f + (m.detail >= Detail::Normal ? 90 * k : 0) + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        cv.plate(full(cv));
        // Shift lights: green, then yellow, then red; all flash in the accent at the limiter.
        constexpr int kLeds = 15;
        const float frac = p.maxRpm > 0 ? p.rpm / p.maxRpm : 0;
        const float start = 0.70f;
        const bool shift = frac > 0.97f;
        const bool flashOn = std::fmod(ctx.now * 8, 1.0) < 0.5;
        const float left = m.pad, right = cv.width() - m.pad;
        const float lw = (right - left) / kLeds, ledTop = m.pad;
        for (int i = 0; i < kLeds; ++i) {
            const float at = start + (1 - start) * (i + 1) / kLeds * 0.97f;
            const bool lit = frac >= at;
            Rgba col = i < 6 ? c::kGood : i < 11 ? c::kWarn : c::kBad;
            if (shift) col = flashOn ? cv.accent() : col.withAlpha(0.15f);
            const float x = left + i * lw;
            cv.fill({x + 3 * k, ledTop, x + lw - 3 * k, ledTop + 14 * k}, lit || shift ? col : Rgba{1, 1, 1, 0.07f}, 3);
        }
        const float g = gearSize(m), y = ledTop + 26 * k, gearH = g * 1.18f;
        std::wstring gear = p.gear < 0 ? L"R" : p.gear == 0 ? L"N" : std::to_wstring(p.gear);
        cv.text(gear, {left, y, left + g * 0.95f, y + gearH}, g, shift && flashOn ? cv.accent() : c::kText, Align::Center, Font::Number,
                DWRITE_FONT_WEIGHT_SEMI_BOLD);
        const bool mph = ctx.option(0) == 1;
        const float sx = left + g, speed = m.big * 1.05f;
        const float speedTop = y + (gearH - speed * 1.25f - (cv.shows(Detail::Essential) ? m.label * 1.3f : 0)) / 2;
        cv.text(fmt(L"%.0f", p.speed * (mph ? 2.2369363 : 3.6)), {sx, speedTop, right, speedTop + speed * 1.25f}, speed, c::kText,
                Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        const float unitTop = speedTop + speed * 1.25f;
        if (cv.shows(Detail::Essential)) {
            std::wstring unit = mph ? L"mph" : L"km/h";
            if (cv.shows(Detail::Full) && p.rpm > 0) unit = fmt(L"%.0f rpm  ·  ", p.rpm) + unit;
            cv.text(unit, {sx, unitTop, right, unitTop + m.label * 1.3f}, m.label * 0.92f, c::kDim, Align::Right, Font::Label,
                    DWRITE_FONT_WEIGHT_NORMAL);
        }
        if (p.limiter) {
            const float th = m.label * 1.1f;
            kit::tag(cv, L"PIT LIMITER", {sx + 10 * k, unitTop + 2 * k, sx + 10 * k + th * 6, unitTop + 2 * k + th}, c::kWarn);
        }
        if (!cv.shows(Detail::Normal)) return;
        const float ay = y + gearH + 12 * k;
        cv.separator(left, right, ay, 0.12f);
        // Driving aids and balance.
        struct Cell {
            const wchar_t* label;
            std::wstring value;
            bool active;
        };
        const Cell cells[] = {
            {L"TC", p.tcMax > 0 ? std::to_wstring(p.tc) : L"-", p.tcActive},
            {L"ABS", p.absMax > 0 ? std::to_wstring(p.abs) : L"-", p.absActive},
            {L"BB", p.rearBrakeBias > 0 ? fmt(L"%.1f", (1 - p.rearBrakeBias) * 100) : L"-", false},
            {L"MAP", p.motorMapMax > 0 ? std::to_wstring(p.motorMap) : L"-", false},
        };
        const float cw = (right - left) / 4;
        for (int i = 0; i < 4; ++i) {
            const float x = left + i * cw;
            if (cells[i].active) cv.fill({x + 6 * k, ay + 12 * k, x + cw - 6 * k, ay + 86 * k}, c::kWarn.withAlpha(0.22f), 6);
            cv.text(cells[i].label, {x, ay + 14 * k, x + cw, ay + 40 * k}, m.label * 0.75f, c::kDim, Align::Center, Font::Label,
                    DWRITE_FONT_WEIGHT_SEMI_BOLD);
            cv.text(cells[i].value, {x, ay + 40 * k, x + cw, ay + 82 * k}, m.value * 1.05f, cells[i].active ? c::kWarn : c::kText,
                    Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
    static float gearSize(const Metrics& m) { return m.big * 1.9f; }
    WidgetInfo m_info;
};

// ---- Radar -----------------------------------------------------------------------------------------------

class RadarWidget : public Widget {
public:
    RadarWidget() {
        m_info = {"radar", L"Radar", L"Cars around you from above, with a warning when one is alongside", 520, 520, 0.2f,
                  0, -0.12f, 0.9f, true, 90,
                  {{"range", L"Range", {L"15 m", L"25 m", L"40 m"}, 1}, {"autohide", L"Auto hide", {L"On", L"Off"}, 0}}};
        m_info.animated = true;  // moves the cars on between the game's samples, every frame
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        width = height = px(pick(style, 520.0f, 480.0f, 600.0f, 420.0f));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const double ranges[] = {15, 25, 40};
        const double range = ranges[std::clamp(ctx.option(0), 0, 2)];
        const auto& s = ctx.snapshot;
        // How old the sample is: positions are moved on by that much along each car's velocity.
        const double age = s.demo || s.sampledAt <= 0 ? 0.0 : std::clamp(sim::steadySeconds() - s.sampledAt, 0.0, 0.1);
        const auto r = sim::computeRadar(s, range, 4.6, 2.0, age);
        const auto cars = smooth(s, r, ctx.now);
        // Nothing near: draw nothing at all (unless always shown).
        if (ctx.option(1) == 0 && r.cars.empty()) return;
        const float size = cv.width(), mid = size / 2;
        // Usually right in front of you: no panel. Transparent leaves even the shade out.
        if (!cv.transparent()) cv.halo(full(cv), 0.32f);
        const float scale = static_cast<float>((mid - cv.metrics().pad - 10) / range);
        for (double ring = 10; ring < range; ring += 10) cv.ring({mid, mid}, static_cast<float>(ring) * scale, {1, 1, 1, 0.08f}, 1.5f);
        if (r.leftOverlap) cv.glow({mid - 3.4f * 2 * scale - 60, mid - 120, mid - 30, mid + 120}, warn(r.leftCloseness));
        if (r.rightOverlap) cv.glow({mid + 30, mid - 120, mid + 3.4f * 2 * scale + 60, mid + 120}, warn(r.rightCloseness));
        const float cw = 2.0f * scale, ch = 4.6f * scale;
        const sim::Car* me = s.playerCar();
        for (const auto& car : cars) {
            const sim::Car& other = s.cars[car.car];
            Rgba col = classColor(other.carClass);
            if (me && other.carClass == me->carClass) col = c::kText.withAlpha(0.85f);
            cv.rotatedRect({mid + static_cast<float>(car.x) * scale, mid + static_cast<float>(car.y) * scale}, cw, ch,
                           static_cast<float>(-car.heading * 180 / kPi), col, 6);
        }
        cv.rotatedRect({mid, mid}, cw, ch, 0, cv.accent(), 6);
    }

private:
    struct Track {
        double x = 0, y = 0, heading = 0, seen = 0;
    };

    // Eases each car toward where the data puts it, so small steps between samples don't read as twitching.
    std::vector<sim::RadarCar> smooth(const sim::Snapshot& s, const sim::RadarResult& r, double now) {
        const double dt = std::clamp(now - m_lastNow, 0.0, 0.1);
        m_lastNow = now;
        const double k = 1 - std::exp(-dt / 0.045);
        std::vector<sim::RadarCar> out = r.cars;
        for (auto& car : out) {
            Track& t = m_tracks[s.cars[car.car].id];
            const bool fresh = now - t.seen < 0.3 && std::hypot(car.x - t.x, car.y - t.y) < 6;
            if (fresh) {
                t.x += (car.x - t.x) * k;
                t.y += (car.y - t.y) * k;
                t.heading += std::remainder(car.heading - t.heading, 2 * kPi) * k;
            } else {
                t.x = car.x;
                t.y = car.y;
                t.heading = car.heading;
            }
            t.seen = now;
            car.x = t.x;
            car.y = t.y;
            car.heading = t.heading;
        }
        for (auto it = m_tracks.begin(); it != m_tracks.end();) it = now - it->second.seen > 1.0 ? m_tracks.erase(it) : ++it;
        return out;
    }

    static Rgba warn(float closeness) { return mix(c::kWarn, c::kBad, closeness).withAlpha(0.75f); }

    WidgetInfo m_info;
    std::map<int, Track> m_tracks;  // by car slot id
    double m_lastNow = 0;
};
// ---- Damage ----------------------------------------------------------------------------------------------

// Intact parts are grey, so color only ever means damage: yellow, orange, red.
constexpr Rgba kIntact{0.43f, 0.455f, 0.50f, 1};

Rgba damageColor(float k) {
    return k <= sim::kDamageSeen ? kIntact : mix(c::kWarn, c::kBad, (k - 0.1f) / 0.6f);
}
Rgba damageColor(const sim::DamageItem& item) {
    switch (item.kind) {
        case sim::DamageKind::Puncture: return c::kWarn;
        case sim::DamageKind::Body: return item.severity < 0.5f ? c::kWarn : c::kBad;  // as the part itself: some / heavy
        default: return damageColor(item.severity);
    }
}

// The car as the game's own HUD draws it: the body's outline in parts, and at each corner the tyre, the brake and the
// suspension as shapes of their own. Around it, by theme: Standard labels what's damaged, Detailed also says what it
// does to the car, Large lists the worst three, Minimal has the numbers at the corners.
class DamageWidget : public Widget {
public:
    DamageWidget() {
        m_info = {"damage", L"Damage", L"The car from above with its damaged body, suspension and wheels labeled, and aero damage in %",
                  600, 440, 0.2f, -0.42f, -0.3f, 0.75f, true, 10, {}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 600.0f, 760.0f, 700.0f, 344.0f));
        const Car car = place(style, static_cast<float>(width));
        height = px(car.y(kBottom) + (m.detail == Detail::Bare ? m.pad : kit::tail(m)));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        const Metrics& m = cv.metrics();
        const Car car = place(cv.style(), cv.width());
        auto items = sim::damageItems(p);
        const bool known = sim::damageKnown(p);
        cv.plate(full(cv));
        if (p.overheating) {
            cv.title(L"DAMAGE", L"ENGINE OVERHEATING", c::kBad);
        } else {
            cv.title(L"DAMAGE", !known ? L"NO AERO / SUSPENSION DATA" : items.empty() ? L"NO DAMAGE" : L"");
        }
        drawCar(cv, p, car, ctx.now);
        switch (m.detail) {
            case Detail::Bare: corners(cv, p, car); break;
            case Detail::Essential: worst(cv, std::move(items), car, known); break;
            default: callouts(cv, p, items, car); break;
        }
    }

private:
    using Point = D2D1_POINT_2F;

    // The drawing's own units: x from the car's middle, y down, from kTop (the nose) to kBottom (the rear wing).
    static constexpr float kTop = 64, kBottom = 422, kHalfWidth = 118;
    static constexpr float kAxle[2] = {164, 320};
    struct Car {
        float cx = 0, top = 0, u = 1;  // the middle, where y = 0 is, and the scale
        float x(float v) const { return cx + v * u; }
        float y(float v) const { return top + v * u; }
        Point at(float px, float py) const { return {x(px), y(py)}; }
    };
    static Car place(Style style, float width) {
        const Metrics& m = metricsFor(style);
        switch (m.detail) {
            case Detail::Bare: return {width / 2, m.pad - kTop * 0.7f, 0.7f};
            case Detail::Essential: return {m.pad + kHalfWidth * 1.1f, m.top() - kTop * 1.1f, 1.1f};
            default: return {width / 2, 0, kit::scale(m)};
        }
    }

    static void curve(std::vector<Point>& out, Point a, Point b, Point e, Point d) {
        constexpr int kSteps = 12;
        for (int i = 0; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / kSteps, s = 1 - t;
            const float ka = s * s * s, kb = 3 * s * s * t, ke = 3 * s * t * t, kd = t * t * t;
            out.push_back({ka * a.x + kb * b.x + ke * e.x + kd * d.x, ka * a.y + kb * b.y + ke * e.y + kd * d.y});
        }
    }

    static void drawCar(Canvas& cv, const sim::Player& p, const Car& car, double now) {
        const float u = car.u;
        const Rgba gone = c::kBad.withAlpha(std::fmod(now * 2, 1.0) < 0.6 ? 1.0f : 0.35f);  // flashing
        auto body = [&](int zone, const std::vector<Point>& pts) {
            const int dent = sim::bodyDent(p, zone);
            cv.polyline(pts, dent == 0 ? kIntact : dent == 1 ? c::kWarn : c::kBad, 13 * u);
        };
        for (const float s : {-1.0f, 1.0f}) {
            const bool right = s > 0;
            std::vector<Point> front, rear;
            curve(front, car.at(104 * s, 118), car.at(98 * s, 92), car.at(74 * s, 78), car.at(38 * s, 73));
            curve(rear, car.at(104 * s, 366), car.at(102 * s, 382), car.at(88 * s, 390), car.at(38 * s, 390));
            body(right ? sim::kFrontRight : sim::kFrontLeft, front);
            body(right ? sim::kRearRight : sim::kRearLeft, rear);
            body(right ? sim::kRight : sim::kLeft, {car.at(98 * s, 212), car.at(98 * s, 272)});
        }
        std::vector<Point> nose;
        curve(nose, car.at(-32, 72), car.at(-10, 70), car.at(10, 70), car.at(32, 72));
        body(sim::kFront, nose);
        body(sim::kRear, {car.at(-32, 390), car.at(32, 390)});

        // Rear wing, or its outline flashing when it's gone.
        const D2D1_RECT_F wing{car.x(-110), car.y(408), car.x(110), car.y(kBottom)};
        if (!p.partDetached) {
            cv.fill(wing, kIntact, 6 * u);
        } else {
            cv.outline(wing, gone, 3 * u, 6 * u);
        }
        for (int i = 0; i < 4; ++i) {
            const float s = i % 2 == 0 ? -1.0f : 1.0f, y = kAxle[i / 2];
            auto box = [&](float x0, float x1, float half) {
                return D2D1_RECT_F{car.x(std::min(x0 * s, x1 * s)), car.y(y - half), car.x(std::max(x0 * s, x1 * s)), car.y(y + half)};
            };
            const sim::Wheel& wheel = p.wheels[i];
            // The tyre: its outline flashing when the wheel is off, a yellow edge when flat.
            const D2D1_RECT_F tyre = box(80, kHalfWidth, 36);
            if (!wheel.detached) {
                cv.fill(tyre, c::kDim, 12 * u);
                if (wheel.flat) cv.outline(tyre, c::kWarn, 5 * u, 12 * u);
            } else {
                cv.outline(tyre, gone, 3 * u, 12 * u);
            }
            cv.fill(box(68, 76, 22), kIntact, 4 * u);  // the brake
            // The suspension: only an outline while the game hasn't told.
            const std::vector<Point> arm{car.at(26 * s, y - 28), car.at(62 * s, y), car.at(26 * s, y + 28)};
            const float v = p.suspensionDamage[i];
            if (v >= 0 || wheel.detached) {
                cv.polygon(arm, wheel.detached ? c::kBad : damageColor(v));
            } else {
                cv.polyline({arm[0], arm[1], arm[2], arm[0]}, kIntact, 2 * u);
            }
        }
    }

    static std::wstring percent(float v) { return v < 0 ? std::wstring(L"-") : fmt(L"%.0f%%", v * 100); }
    static Rgba numberColor(float v) { return v < 0 ? c::kFaint : v <= sim::kDamageSeen ? c::kDim : damageColor(v); }

    // Text no wider than its box: smaller type rather than an ellipsis.
    static void fitted(Canvas& cv, const std::wstring& s, const D2D1_RECT_F& r, float size, const Rgba& color, Align align,
                       Font font, DWRITE_FONT_WEIGHT weight) {
        const float w = cv.measure(s, size, font, weight), room = r.right - r.left - 1;
        cv.text(s, r, w > room ? size * room / w : size, color, align, font, weight);
    }

    // Minimal: suspension at each corner, aero and body beside the tail.
    static void corners(Canvas& cv, const sim::Player& p, const Car& car) {
        const Metrics& m = cv.metrics();
        const float size = m.value * 0.8f, gap = 6;
        auto number = [&](const std::wstring& s, bool right, float y, const Rgba& color) {
            const float edge = kHalfWidth * car.u + gap;
            const D2D1_RECT_F r = right ? D2D1_RECT_F{car.cx + edge, y - size * 0.7f, cv.width() - 6, y + size * 0.7f}
                                        : D2D1_RECT_F{6, y - size * 0.7f, car.cx - edge, y + size * 0.7f};
            fitted(cv, s, r, size, color, right ? Align::Left : Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        };
        for (int i = 0; i < 4; ++i) {
            const bool off = p.wheels[i].detached;
            const float v = p.suspensionDamage[i];
            number(off ? L"OFF" : percent(v), i % 2 == 1, car.y(kAxle[i / 2]), off ? c::kBad : numberColor(v));
        }
        const float y = car.y(kBottom) - size * 0.6f, labelH = m.label;
        const float body = sim::bodyDamage(p);
        for (const bool right : {false, true}) {
            const float v = right ? body : p.aeroDamage;
            const D2D1_RECT_F r = right ? D2D1_RECT_F{cv.width() - m.pad - 60, 0, cv.width() - m.pad, 0} : D2D1_RECT_F{m.pad, 0, m.pad + 60, 0};
            const Align a = right ? Align::Right : Align::Left;
            cv.text(right ? L"Body" : L"Aero", {r.left, y - size * 0.7f - labelH, r.right, y - size * 0.6f}, m.label * 0.85f, c::kDim, a,
                    Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            fitted(cv, percent(v), {r.left, y - size * 0.7f, r.right, y + size * 0.7f}, size, numberColor(v), a, Font::Number,
                   DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

    // Large: the worst three, big, beside the car.
    static void worst(Canvas& cv, std::vector<sim::DamageItem> items, const Car& car, bool known) {
        const Metrics& m = cv.metrics();
        const float x0 = car.x(kHalfWidth) + 44, x1 = cv.width() - m.pad;
        const float top = car.y(kTop), bottom = car.y(kBottom);
        if (items.empty()) {
            if (known) cv.text(L"OK", {x0, top, x1, bottom}, m.big, c::kDim, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            return;
        }
        std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.severity > b.severity; });
        constexpr size_t kMost = 3;
        const float moreH = m.label * 1.3f, block = (bottom - top - moreH) / kMost;
        for (size_t i = 0; i < std::min(items.size(), kMost); ++i) {
            const float y = top + i * block;
            cv.text(items[i].label, {x0, y, x1, y + m.label * 1.25f}, m.label, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            fitted(cv, items[i].name, {x0, y + m.label * 1.2f, x1, y + m.label * 1.2f + m.value * 1.45f}, m.value * 1.25f,
                   damageColor(items[i]), Align::Left, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        }
        if (items.size() > kMost) {
            cv.text(L"+" + std::to_wstring(items.size() - kMost) + L" more", {x0, bottom - moreH, x1, bottom}, m.label * 0.9f, c::kDim,
                    Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

    // Standard and Detailed: a line from each damaged part to its label beside the car.
    static void callouts(Canvas& cv, const sim::Player& p, const std::vector<sim::DamageItem>& items, const Car& car) {
        const Metrics& m = cv.metrics();
        const bool tips = cv.shows(Detail::Full);
        const float u = car.u;
        const float nameSize = tips ? m.label : m.value * 0.8f, smallSize = tips ? m.label * 0.95f : m.label * 0.72f;
        const float gap = (nameSize + smallSize) * 1.25f;  // one label to the next
        struct Label {
            const sim::DamageItem* item;
            Point from;
            float y;
        };
        std::vector<Label> sides[2];
        for (const auto& item : items) {
            float x = 0, y = 0;
            int side = item.where % 2;
            switch (item.kind) {
                case sim::DamageKind::Aero: {
                    // The whole car, so no line: under the title.
                    const float ay = car.y(56), h = m.label * 1.25f;
                    cv.text(L"Aero " + item.name, {m.pad, ay, car.cx, ay + h}, m.label * 0.95f, damageColor(item), Align::Left,
                            Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
                    if (tips) {
                        cv.text(item.tip, {m.pad, ay + h, car.cx, ay + h + smallSize * 1.3f}, smallSize, c::kText, Align::Left,
                                Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
                    }
                    continue;
                }
                case sim::DamageKind::Body:
                    switch (item.where) {
                        case sim::kFront: side = 1, x = 24, y = 71; break;
                        case sim::kRear: side = 0, x = 24, y = 390; break;
                        case sim::kLeft:
                        case sim::kRight: side = item.where == sim::kRight, x = 98, y = 242; break;
                        case sim::kFrontLeft:
                        case sim::kFrontRight: side = item.where == sim::kFrontRight, x = 88, y = 94; break;
                        default: side = item.where == sim::kRearRight, x = 88, y = 384; break;
                    }
                    break;
                case sim::DamageKind::Suspension: x = 40, y = kAxle[item.where / 2]; break;
                case sim::DamageKind::WheelOff: x = 99, y = kAxle[item.where / 2]; break;
                case sim::DamageKind::Puncture: x = 99, y = kAxle[item.where / 2] + 22; break;
                case sim::DamageKind::WingOff: side = 0, x = 104, y = 415; break;
            }
            // From the nose the line goes up and out, clear of the front corner.
            const bool nose = item.kind == sim::DamageKind::Body && item.where == sim::kFront;
            sides[side].push_back({&item, car.at(side ? x : -x, y), car.y(nose ? (p.overheating ? 72.0f : 50.0f) : y)});
        }
        for (int side = 0; side < 2; ++side) {
            auto& labels = sides[side];
            // The left side starts under the aero number.
            const float first = side ? car.y(50) : car.y(56) + m.label * 1.25f + (tips ? smallSize * 1.3f : 0) + nameSize * 1.1f;
            const float last = cv.height() - smallSize * 1.25f - m.pad * 0.3f;
            // More than fits: the car still shows them, the least bad go without a label.
            const size_t most = static_cast<size_t>(std::max(1.0f, std::floor((last - first) / gap) + 1));
            while (labels.size() > most) {
                labels.erase(std::min_element(labels.begin(), labels.end(), [](const Label& a, const Label& b) {
                    return a.item->severity < b.item->severity;
                }));
            }
            std::stable_sort(labels.begin(), labels.end(), [](const Label& a, const Label& b) { return a.from.y < b.from.y; });
            // As close to their parts as they get without covering each other.
            for (size_t i = 0; i < labels.size(); ++i) labels[i].y = std::max(labels[i].y, i ? labels[i - 1].y + gap : first);
            for (size_t i = labels.size(); i-- > 0;) {
                labels[i].y = std::min(labels[i].y, i + 1 == labels.size() ? last : labels[i + 1].y - gap);
            }
            const float s = side ? 1.0f : -1.0f;
            const float elbow = car.x(128 * s), end = car.x(148 * s), edge = end + s * 7 * u;
            const Align align = side ? Align::Left : Align::Right;
            for (const Label& l : labels) {
                const Rgba color = damageColor(*l.item);
                const std::vector<Point> path{l.from, {elbow, l.y}, {end, l.y}};
                cv.polyline(path, {0.05f, 0.055f, 0.07f, 0.9f}, 6 * u);  // sets the line off from the parts it crosses
                cv.polyline(path, color, 2.2f * u);
                cv.circle(l.from, 6 * u, {0.05f, 0.055f, 0.07f, 1});
                cv.circle(l.from, 4 * u, color);
                const float margin = m.pad * 0.5f;
                const D2D1_RECT_F r = side ? D2D1_RECT_F{edge, 0, cv.width() - margin, 0} : D2D1_RECT_F{margin, 0, edge, 0};
                const float upperSize = tips ? nameSize : smallSize, lowerSize = tips ? smallSize : nameSize;
                const D2D1_RECT_F upper{r.left, l.y - upperSize * 1.2f, r.right, l.y};
                const D2D1_RECT_F lower{r.left, l.y, r.right, l.y + lowerSize * 1.25f};
                if (tips) {
                    const bool named = l.item->kind == sim::DamageKind::WingOff;  // "REAR WING OFF" says it all
                    fitted(cv, named ? l.item->name : l.item->label + L" " + l.item->name, upper, upperSize, color, align, Font::Number,
                           DWRITE_FONT_WEIGHT_SEMI_BOLD);
                    fitted(cv, l.item->tip, lower, lowerSize, c::kText, align, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
                } else {
                    fitted(cv, l.item->label, upper, upperSize, c::kDim, align, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
                    fitted(cv, l.item->name, lower, lowerSize, color, align, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
                }
            }
        }
    }

    WidgetInfo m_info;
};

}  // namespace

const std::vector<ShortcutDef>& racingShortcuts() {
    static const std::vector<ShortcutDef> kShortcuts = {
        {kGameRecenterShortcut, L"The game's recenter button",
         L"Set it to the button that LMU has for “VR : Re-Center head position”. The game recenters by itself and doesn't "
         L"tell anyone; seeing the button, the overlay moves the widgets that stay in the game along with the cockpit."}};
    return kShortcuts;
}

std::vector<std::unique_ptr<Widget>> makeRacingWidgets() {
    std::vector<std::unique_ptr<Widget>> out;
    out.push_back(std::make_unique<DeltaWidget>());
    out.push_back(std::make_unique<LapTimesWidget>());
    out.push_back(std::make_unique<RelativeWidget>());
    out.push_back(std::make_unique<StandingsWidget>());
    out.push_back(std::make_unique<FuelWidget>());
    out.push_back(std::make_unique<TyresWidget>());
    out.push_back(std::make_unique<InputsWidget>());
    out.push_back(std::make_unique<GearWidget>());
    out.push_back(std::make_unique<RadarWidget>());
    out.push_back(std::make_unique<DamageWidget>());
    return out;
}

}  // namespace pd::widgets
