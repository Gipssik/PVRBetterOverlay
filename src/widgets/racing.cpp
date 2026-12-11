// The racing widgets that come with the overlay, modeled on TinyPedal's (GPL-3.0,
// https://github.com/TinyPedal/TinyPedal): delta, lap times, relative, standings, fuel, tyres, inputs,
// gear / revs and the proximity radar. Each one only draws; the numbers come from sim/simcalc and the
// trackers, so they're the same in VR and in previews.

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <deque>
#include <map>

#include "sim/simcalc.h"
#include "widgets/widget.h"

namespace pd::widgets {

namespace {
using sim::formatDelta;
using sim::formatLapTime;
namespace c = colors;

constexpr float kPad = 24;      // content inset from the panel's edge
constexpr float kHeadTop = 16;  // where headings sit
constexpr float kHeadH = 30;
constexpr double kPi = 3.14159265358979;

std::wstring fmt(const wchar_t* format, double v) {
    wchar_t buf[64];
    swprintf(buf, 64, format, v);
    return buf;
}

D2D1_RECT_F full(const Canvas& cv) { return {0, 0, cv.width(), cv.height()}; }

void title(Canvas& cv, const wchar_t* text) { cv.heading(text, {kPad, kHeadTop, cv.width() - kPad, kHeadTop + kHeadH}); }

// Small text at the right end of the heading row.
void headNote(Canvas& cv, const std::wstring& text, const Rgba& color, Font font = Font::Label) {
    cv.text(text, {kPad, kHeadTop, cv.width() - kPad, kHeadTop + kHeadH}, 20, color, Align::Right, font,
            DWRITE_FONT_WEIGHT_NORMAL);
}

// A small outlined tag ("PIT", "LIM").
void tag(Canvas& cv, const wchar_t* text, const D2D1_RECT_F& r, const Rgba& color) {
    cv.outline(r, color, 1.5f, 4);
    cv.text(text, r, (r.bottom - r.top) * 0.62f, color, Align::Center, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

// ---- Delta -----------------------------------------------------------------------------------------------

class DeltaWidget : public Widget {
public:
    DeltaWidget() {
        m_info = {"delta", L"Delta", L"Time against your best lap here, with a gain / loss bar", 620, 230, 0.26f,
                  0, -0.06f, 0.85f, true, 30, {{"scale", L"Bar scale", {L"±1 s", L"±2 s", L"±5 s"}, 1}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = ctx.derived;
        cv.plate(full(cv));
        title(cv, L"DELTA");
        headNote(cv, d.bestLap > 0 ? L"Best " + formatLapTime(d.bestLap) : L"No best lap yet", c::kDim, Font::Number);
        const D2D1_RECT_F big{kPad, 52, cv.width() - kPad, 158};
        if (!d.deltaValid) {
            cv.text(L"-.---", big, 84, c::kFaint, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            return;
        }
        const bool faster = d.delta < 0;
        const Rgba tone = faster ? c::kGood : c::kBad;
        cv.text(formatDelta(d.delta), big, 84, tone, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        // Gaining (left, green) or losing (right, red), around the middle.
        const float scales[] = {1, 2, 5};
        const float scale = scales[std::clamp(ctx.option(0), 0, 2)];
        const float mid = cv.width() / 2, half = cv.width() / 2 - kPad, y = 178, h = 8;
        cv.fill({mid - half, y, mid + half, y + h}, {1, 1, 1, 0.08f}, h / 2);
        const float k = std::clamp(static_cast<float>(d.delta) / scale, -1.0f, 1.0f) * half;
        if (k < 0) cv.fill({mid + k, y, mid, y + h}, tone, h / 2);
        if (k > 0) cv.fill({mid, y, mid + k, y + h}, tone, h / 2);
        cv.fill({mid - 1, y - 7, mid + 1, y + h + 7}, c::kText);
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
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = ctx.derived;
        const auto& p = ctx.snapshot.player;
        cv.plate(full(cv));
        title(cv, L"LAP TIMES");
        if (p.lapInvalid) headNote(cv, L"INVALID", c::kBad);
        struct Row {
            const wchar_t* label;
            double time;
            Rgba color;
        };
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
        const Row rows[] = {
            {L"Current", p.currentLapTime, p.lapInvalid ? c::kBad : c::kText},
            {L"Last", d.lastLap, !d.lastLapValid ? c::kBad : lastIsBest ? c::kPurple : c::kText},
            {L"Best", myBest, mineIsFastest ? c::kPurple : c::kGood},
            {L"Fastest", fastestTime, c::kPurple},
            {L"Estimated", d.estimatedLap, estColor},
        };
        float y = 58;
        for (const auto& r : rows) {
            cv.text(r.label, {kPad, y, 240, y + 52}, 24, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            if (fastest >= 0 && std::wcscmp(r.label, L"Fastest") == 0) {
                // Whose it is, between the label and the time.
                cv.text(mineIsFastest ? L"You" : sim::displayName(s.cars[fastest].driver, true), {kPad + 100, y, 330, y + 52}, 20,
                        c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            }
            cv.text(formatLapTime(r.time), {330, y, cv.width() - kPad, y + 52}, 36, r.time > 0 ? r.color : c::kFaint,
                    Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            y += 54;
        }
    }

private:
    WidgetInfo m_info;
};

// ---- Relative --------------------------------------------------------------------------------------------

// Place in class, behind a thin strip in the class color.
void placeCell(Canvas& cv, const sim::Car& car, float x, float y, float h) {
    cv.fill({x, y + 10, x + 4, y + h - 10}, classColor(car.carClass));
    wchar_t buf[16];
    swprintf(buf, 16, L"%d", car.classPlace);
    cv.text(buf, {x + 8, y, x + 64, y + h}, 28, c::kText, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
}

class RelativeWidget : public Widget {
public:
    RelativeWidget() {
        m_info = {"relative", L"Relative", L"Cars nearest on track: - ahead of you, + behind, laps up / down", 900, 600,
                  0.32f, 0.42f, -0.02f, 0.8f, true, 10,
                  {{"rows", L"Cars", {L"2 + 2", L"3 + 3", L"4 + 4"}, 1}, {"names", L"Names", {L"Full", L"Short"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& s = ctx.snapshot;
        const int each = 2 + std::clamp(ctx.option(0), 0, 2);
        const bool shortNames = ctx.option(1) == 1;
        const auto rows = sim::computeRelative(s, each, each);
        constexpr float kRowH = 52, kTop = 58;
        const float height = std::min(cv.height(), kTop + (2 * each + 1) * kRowH + 18);
        cv.plate({0, 0, cv.width(), height});
        title(cv, L"RELATIVE");
        // Pad so the player sits in the middle row even with few cars around.
        int aheadCount = 0;
        for (const auto& r : rows) aheadCount += r.gap > 0 ? 1 : 0;
        float y = kTop + (each - aheadCount) * kRowH;
        const float right = cv.width() - kPad;
        for (const auto& r : rows) {
            const sim::Car& car = s.cars[r.car];
            const bool me = r.car == s.playerIndex;
            if (me) cv.fill({kPad - 8, y + 3, right + 8, y + kRowH - 3}, cv.accent().withAlpha(0.18f), 6);
            placeCell(cv, car, kPad, y, kRowH);
            // Cars laps ahead of you in red, lapped cars in blue, as in the game.
            const Rgba tone = me ? c::kText : r.lapDiff > 0 ? c::kBad : r.lapDiff < 0 ? c::kCool : c::kText;
            float nameRight = right - 250;
            if (car.inPits) {
                tag(cv, L"PIT", {nameRight - 58, y + 13, nameRight, y + kRowH - 13}, c::kWarn);
                nameRight -= 70;
            }
            cv.text(sim::displayName(car.driver, shortNames), {kPad + 84, y, nameRight, y + kRowH}, 28, tone, Align::Left,
                    Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            if (!me && r.lapDiff != 0) {
                cv.text((r.lapDiff > 0 ? L"+" : L"") + std::to_wstring(r.lapDiff) + L"L", {right - 240, y, right - 150, y + kRowH},
                        22, tone.withAlpha(0.8f), Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            }
            // Signed like the game's relative: - for cars ahead, + behind. Always white: the name carries the color.
            if (!me) {
                cv.text(fmt(L"%+.1f", -r.gap), {right - 150, y, right, y + kRowH}, 30, c::kText, Align::Right, Font::Number,
                        DWRITE_FONT_WEIGHT_NORMAL);
            }
            y += kRowH;
        }
        if (rows.empty()) {
            cv.text(L"Waiting for the session", {kPad, kTop, right, kTop + kRowH}, 24, c::kDim, Align::Left, Font::Label,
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
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& s = ctx.snapshot;
        const int rowsOptions[] = {7, 9, 12};
        sim::StandingsOptions o;
        o.playerClassRows = rowsOptions[std::clamp(ctx.option(0), 0, 2)];
        o.otherClassRows = std::clamp(ctx.option(1), 0, 3);
        const bool shortNames = ctx.option(2) == 1;
        const auto rows = sim::computeStandings(s, o);
        constexpr float kRowH = 46, kHeader = 44, kGapH = 24, kTop = 54;
        float height = kTop + 18;
        for (const auto& r : rows) height += (r.car < 0 ? kGapH : kRowH) + (r.classHeader ? kHeader : 0);
        height = std::min(height, cv.height());
        cv.plate({0, 0, cv.width(), height});
        title(cv, s.session.isRace() ? L"STANDINGS" : L"BEST LAPS");

        const float right = cv.width() - kPad;
        float y = kTop;
        for (const auto& r : rows) {
            if (y + kRowH > cv.height() - 16) break;
            if (r.car < 0) {
                cv.text(L"⋯", {kPad, y, right, y + kGapH}, 22, c::kFaint, Align::Center);
                y += kGapH;
                continue;
            }
            const sim::Car& car = s.cars[r.car];
            if (r.classHeader) {
                const Rgba cls = classColor(car.carClass);
                cv.fill({kPad, y + kHeader / 2 - 2, kPad + 18, y + kHeader / 2 + 4}, cls);
                cv.text(sim::widen(car.carClass), {kPad + 28, y + 4, right, y + kHeader}, 22, cls, Align::Left, Font::Label,
                        DWRITE_FONT_WEIGHT_SEMI_BOLD);
                cv.separator(kPad + 200, right, y + kHeader / 2 + 3, 0.10f);
                y += kHeader;
            }
            const bool me = r.car == s.playerIndex;
            if (me) cv.fill({kPad - 8, y + 3, right + 8, y + kRowH - 3}, cv.accent().withAlpha(0.18f), 6);
            wchar_t pos[16];
            swprintf(pos, 16, L"%d", car.classPlace);
            cv.text(pos, {kPad, y, kPad + 56, y + kRowH}, 26, c::kText, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            float nameRight = right - 330;
            if (car.inPits) {
                tag(cv, L"PIT", {nameRight - 56, y + 11, nameRight, y + kRowH - 11}, c::kWarn);
                nameRight -= 68;
            }
            cv.text(sim::displayName(car.driver, shortNames), {kPad + 70, y, nameRight, y + kRowH}, 26, c::kText, Align::Left,
                    Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            cv.text(formatLapTime(car.bestLap), {right - 320, y, right - 160, y + kRowH}, 24,
                    car.bestLap > 0 ? c::kDim : c::kFaint, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            std::wstring gap;
            if (car.classPlace == 1) {
                gap = s.session.isRace() ? L"Leader" : L"";
            } else if (r.lapsToLeader > 0) {
                gap = L"+" + std::to_wstring(r.lapsToLeader) + L" L";
            } else if (r.gapToLeader > 0) {
                gap = fmt(L"+%.1f", r.gapToLeader);
            }
            cv.text(gap, {right - 150, y, right, y + kRowH}, 26, me ? c::kText : c::kDim, Align::Right, Font::Number,
                    DWRITE_FONT_WEIGHT_NORMAL);
            y += kRowH;
        }
        if (rows.empty()) {
            cv.text(L"Waiting for the session", {kPad, kTop, right, kTop + kRowH}, 24, c::kDim, Align::Left, Font::Label,
                    DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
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
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = ctx.derived;
        cv.plate(full(cv));
        const bool energy = d.energy.valid && d.energy.remaining > 0;
        const float split = energy ? cv.width() / 2 : cv.width() - kPad;
        column(cv, L"FUEL", d.fuel, false, kPad, energy ? split - 14 : split);
        if (energy) column(cv, L"ENERGY", d.energy, true, split + 14, cv.width() - kPad);
    }

private:
    static void column(Canvas& cv, const wchar_t* name, const sim::Derived::Usage& u, bool fraction, float x0, float x1) {
        cv.heading(name, {x0, kHeadTop, x1, kHeadTop + kHeadH});
        auto amount = [&](double v) { return fraction ? fmt(L"%.1f%%", v * 100) : fmt(L"%.1f", v); };
        const bool low = u.valid && u.perLap > 0 && u.lapsLeft < 2;
        cv.text(u.valid ? amount(u.remaining) : L"-", {x0, 52, x1, 120}, 56, low ? c::kBad : c::kText, Align::Left, Font::Number,
                DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!fraction) cv.text(L"L", {x0, 52, x1, 120}, 26, c::kDim, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        cv.bar({x0, 128, x1, 134}, u.capacity > 0 ? u.remaining / u.capacity : 0, low ? c::kBad : cv.accent(), false, 3);
        struct Row {
            const wchar_t* label;
            std::wstring value;
            Rgba color;
        };
        const bool known = u.valid && u.perLap > 0;
        Row rows[3] = {
            {L"Per lap", known ? amount(u.perLap) : L"-", c::kText},
            {L"Laps left", known ? fmt(L"%.1f", u.lapsLeft) : L"-", low ? c::kBad : c::kText},
            {L"To finish", L"-", c::kText},
        };
        if (u.toFinishValid) {
            rows[2] = u.toFinish > 0 ? Row{L"Add", amount(u.toFinish), c::kWarn} : Row{L"Spare", amount(-u.toFinish), c::kGood};
        }
        float y = 150;
        for (const auto& r : rows) {
            cv.text(r.label, {x0, y, x1, y + 60}, 24, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            cv.text(r.value, {x0, y, x1, y + 60}, 32, r.color, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            y += 64;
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
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        cv.plate(full(cv));
        title(cv, L"TYRES");
        std::wstring compound = sim::widen(p.frontCompound);
        if (p.rearCompound != p.frontCompound && !p.rearCompound.empty()) compound += L" / " + sim::widen(p.rearCompound);
        headNote(cv, compound, c::kDim);
        const float w = (cv.width() - 2 * kPad - 24) / 2, h = 214;
        for (int i = 0; i < 4; ++i) {
            const float x = kPad + (i % 2) * (w + 24), y = 62 + (i / 2) * (h + 18);
            wheel(cv, p.wheels[i], {x, y, x + w, y + h}, i % 2 == 1, ctx.option(0), ctx.option(1) == 1);
        }
    }

private:
    static void wheel(Canvas& cv, const sim::Wheel& wh, const D2D1_RECT_F& r, bool right, int pressureUnit, bool fahrenheit) {
        auto temp = [&](float celsius) { return fmt(L"%.0f°", fahrenheit ? celsius * 9 / 5 + 32 : celsius); };
        // The tyre: three columns (as the game orders them) colored by temperature.
        const float tw = 126, tx = right ? r.right - tw : r.left;
        const float colW = tw / 3;
        float avg = 0;
        for (int k = 0; k < 3; ++k) {
            const Rgba col = wh.flat || wh.detached ? c::kFaint : temperatureColor(wh.surfaceC[k], wh.optimalC);
            cv.fill({tx + k * colW + 1.5f, r.top, tx + (k + 1) * colW - 1.5f, r.top + 144}, col.withAlpha(0.8f), 6);
            avg += wh.surfaceC[k] / 3;
        }
        cv.text(temp(avg), {tx, r.top, tx + tw, r.top + 144}, 30, {0.04f, 0.05f, 0.06f, 1}, Align::Center, Font::Number,
                DWRITE_FONT_WEIGHT_SEMI_BOLD);
        // Wear under the tyre.
        cv.bar({tx, r.top + 156, tx + tw, r.top + 162}, wh.wear, wh.wear < 0.3f ? c::kBad : wh.wear < 0.6f ? c::kWarn : c::kGood,
               false, 3);
        cv.text(fmt(L"%.0f%%", wh.wear * 100), {tx, r.top + 166, tx + tw, r.top + 202}, 22, c::kDim, Align::Center, Font::Number,
                DWRITE_FONT_WEIGHT_NORMAL);
        // Pressure and brake temperature beside it.
        const float ix0 = right ? r.left : r.left + tw + 14, ix1 = right ? r.right - tw - 14 : r.right;
        const Align a = right ? Align::Right : Align::Left;
        std::wstring pressure;
        switch (pressureUnit) {
            case 1: pressure = fmt(L"%.1f", wh.pressureKpa * 0.1450377); break;
            case 2: pressure = fmt(L"%.2f", wh.pressureKpa / 100.0); break;
            default: pressure = fmt(L"%.1f", wh.pressureKpa); break;
        }
        const wchar_t* units[] = {L"kPa", L"psi", L"bar"};
        cv.text(pressure, {ix0, r.top + 4, ix1, r.top + 52}, 34, c::kText, a, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        cv.text(units[std::clamp(pressureUnit, 0, 2)], {ix0, r.top + 50, ix1, r.top + 78}, 20, c::kDim, a, Font::Label,
                DWRITE_FONT_WEIGHT_NORMAL);
        cv.text(L"Brake", {ix0, r.top + 108, ix1, r.top + 136}, 20, c::kDim, a, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        const Rgba brake = wh.brakeC > 900 ? c::kBad : wh.brakeC > 700 ? c::kWarn : wh.brakeC < 200 ? c::kCool : c::kText;
        cv.text(temp(wh.brakeC), {ix0, r.top + 134, ix1, r.top + 178}, 30, brake, a, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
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
    void canvasSize(const std::vector<int>& options, int& width, int& height) const override {
        const bool graph = options.size() > 0 && options[0] == 1;
        const int steering = options.size() > 1 ? options[1] : 0;
        static constexpr int kSizes[2][3][2] = {{{440, 360}, {640, 300}, {320, 300}},  // bars: bar, wheel, hidden
                                                {{720, 330}, {860, 280}, {640, 260}}}; // graph
        const auto& s = kSizes[graph ? 1 : 0][std::clamp(steering, 0, 2)];
        width = s[0];
        height = s[1];
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        const bool graph = ctx.option(0) == 1;
        const int steering = std::clamp(ctx.option(1), 0, 2);
        const bool clutch = ctx.option(2) == 0;
        record(ctx);
        cv.plate(full(cv));
        const float w = cv.width(), h = cv.height();
        // The pedals take what the steering leaves.
        D2D1_RECT_F pedals{kPad, kPad, w - kPad, h - kPad};
        if (steering == 0) pedals.bottom = h - kPad - 44;
        if (steering == 1) pedals.right = w - kPad - (h - 2 * kPad) - 24;
        if (graph) {
            drawGraph(cv, pedals, clutch, ctx.now);
        } else {
            drawBars(cv, pedals, p, clutch);
        }
        if (steering == 0) steerBar(cv, {kPad, h - kPad - 12, w - kPad, h - kPad}, p.steering);
        if (steering == 1) {
            const float size = h - 2 * kPad;
            wheel(cv, {w - kPad - size / 2, h / 2}, size / 2, p);
        }
    }

private:
    struct Sample {
        double t;
        float throttle, brake, clutch, rawThrottle, rawBrake;
    };
    static constexpr double kWindow = 5;  // seconds of trace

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

    void drawBars(Canvas& cv, const D2D1_RECT_F& area, const sim::Player& p, bool clutch) const {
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
        const float n = static_cast<float>(pedals.size());
        const float gap = 22, bw = std::min(52.0f, (area.right - area.left - gap * (n - 1)) / n);
        float x = (area.left + area.right - (n * bw + (n - 1) * gap)) / 2;
        const float top = area.top + 4, bottom = area.bottom - 30;
        for (const auto& pd : pedals) {
            pedalBar(cv, {x, top, x + bw, bottom}, pd.value, pd.raw, pd.color);
            cv.text(pd.label, {x - 10, bottom + 4, x + bw + 10, area.bottom}, 20, c::kDim, Align::Center, Font::Label,
                    DWRITE_FONT_WEIGHT_SEMI_BOLD);
            if (pd.limiter) tag(cv, L"LIM", {x - 6, top + 6, x + bw + 6, top + 30}, c::kWarn);
            x += bw + gap;
        }
    }

    void drawGraph(Canvas& cv, const D2D1_RECT_F& area, bool clutch, double now) const {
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
            cv.polyline(pts, color, width);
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
        cv.fill({mid - 1, r.top - 6, mid + 1, r.bottom + 6}, c::kText);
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
        cv.text(fmt(L"%.0f°", degrees), {center.x - inner, center.y - inner * 0.5f, center.x + inner, center.y + inner * 0.5f},
                radius * 0.24f, c::kText, Align::Center, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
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
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        cv.plate(full(cv));
        // Shift lights: green, then yellow, then red; all flash in the accent at the limiter.
        constexpr int kLeds = 15;
        const float frac = p.maxRpm > 0 ? p.rpm / p.maxRpm : 0;
        const float start = 0.70f;
        const bool shift = frac > 0.97f;
        const bool flashOn = std::fmod(ctx.now * 8, 1.0) < 0.5;
        const float lw = (cv.width() - 2 * kPad) / kLeds;
        for (int i = 0; i < kLeds; ++i) {
            const float at = start + (1 - start) * (i + 1) / kLeds * 0.97f;
            const bool lit = frac >= at;
            Rgba col = i < 6 ? c::kGood : i < 11 ? c::kWarn : c::kBad;
            if (shift) col = flashOn ? cv.accent() : col.withAlpha(0.15f);
            const float x = kPad + i * lw;
            cv.fill({x + 3, 26, x + lw - 3, 40}, lit || shift ? col : Rgba{1, 1, 1, 0.07f}, 3);
        }
        std::wstring gear = p.gear < 0 ? L"R" : p.gear == 0 ? L"N" : std::to_wstring(p.gear);
        cv.text(gear, {kPad, 52, 220, 218}, 140, shift && flashOn ? cv.accent() : c::kText, Align::Center, Font::Number,
                DWRITE_FONT_WEIGHT_SEMI_BOLD);
        const bool mph = ctx.option(0) == 1;
        const float right = cv.width() - kPad;
        cv.text(fmt(L"%.0f", p.speed * (mph ? 2.2369363 : 3.6)), {230, 70, right, 166}, 76, c::kText, Align::Right, Font::Number,
                DWRITE_FONT_WEIGHT_NORMAL);
        cv.text(mph ? L"mph" : L"km/h", {230, 164, right, 196}, 22, c::kDim, Align::Right, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        if (p.limiter) tag(cv, L"PIT LIMITER", {240, 168, 400, 194}, c::kWarn);
        cv.separator(kPad, right, 234, 0.12f);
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
        const float cw = (cv.width() - 2 * kPad) / 4;
        for (int i = 0; i < 4; ++i) {
            const float x = kPad + i * cw;
            if (cells[i].active) cv.fill({x + 6, 246, x + cw - 6, 320}, c::kWarn.withAlpha(0.22f), 6);
            cv.text(cells[i].label, {x, 248, x + cw, 274}, 18, c::kDim, Align::Center, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            cv.text(cells[i].value, {x, 274, x + cw, 316}, 32, cells[i].active ? c::kWarn : c::kText, Align::Center, Font::Number,
                    DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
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
        // Usually right in front of you: no panel. Float leaves even the shade out.
        if (cv.style() != Style::Float) cv.halo(full(cv), 0.32f);
        const float scale = static_cast<float>((mid - kPad - 10) / range);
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

// 0 intact .. 1 destroyed: green, yellow, red.
Rgba damageColor(float k) {
    if (k <= 0.005f) return c::kGood;
    return k < 0.5f ? mix(c::kGood, c::kWarn, k * 2) : mix(c::kWarn, c::kBad, (k - 0.5f) * 2);
}

class DamageWidget : public Widget {
public:
    DamageWidget() {
        m_info = {"damage", L"Damage", L"The car from above with its damaged parts, and aero, body and suspension damage in %",
                  600, 440, 0.2f, -0.42f, -0.3f, 0.75f, true, 10, {}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& p = ctx.snapshot.player;
        cv.plate(full(cv));
        title(cv, L"DAMAGE");
        if (p.overheating) headNote(cv, L"ENGINE OVERHEATING", c::kBad);
        drawCar(cv, p, {kPad + 44, 66, kPad + 44 + 160, 410}, ctx.now);

        // Numbers on the right.
        const float x0 = kPad + 270, x1 = cv.width() - kPad;
        float y = 66;
        auto row = [&](const wchar_t* label, float damage, bool known) {
            cv.text(label, {x0, y, x1, y + 40}, 24, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            cv.text(known ? fmt(L"%.0f%%", damage * 100) : L"-", {x0, y, x1, y + 40}, 32, known ? damageColor(damage) : c::kFaint,
                    Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            cv.bar({x0, y + 44, x1, y + 49}, known ? damage : 0, known ? damageColor(damage) : c::kFaint, false, 2);
            y += 70;
        };
        int dentSum = 0;
        for (int d : p.dents) dentSum += std::clamp(d, 0, 2);
        row(L"Aero", p.aeroDamage, p.aeroDamage >= 0);
        row(L"Body", std::min(1.0f, dentSum / 16.0f + (p.partDetached ? 0.25f : 0.0f)), true);
        cv.text(L"Suspension", {x0, y, x1, y + 40}, 24, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        y += 44;
        const wchar_t* names[] = {L"FL", L"FR", L"RL", L"RR"};
        const float half = (x1 - x0) / 2;
        for (int i = 0; i < 4; ++i) {
            const float cx = x0 + (i % 2) * half, cy = y + (i / 2) * 46;
            const float k = p.suspensionDamage[i];
            const bool off = p.wheels[i].detached;
            cv.text(names[i], {cx, cy, cx + half - 10, cy + 42}, 20, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            cv.text(off ? L"OFF" : k >= 0 ? fmt(L"%.0f%%", k * 100) : L"-", {cx, cy, cx + half - 14, cy + 42}, 28,
                    off ? c::kBad : k >= 0 ? damageColor(k) : c::kFaint, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
    // Eight body panels around a cabin, wheels at the corners, the rear wing behind.
    static void drawCar(Canvas& cv, const sim::Player& p, const D2D1_RECT_F& r, double now) {
        const float w = r.right - r.left, h = r.bottom - r.top, gap = 5;
        const float side = w * 0.3f, rowH = h * 0.26f;
        // The game's order of p.dents, drawn as: front left, front, front right, left, right, rear left, rear,
        // rear right (TinyPedal's mapping).
        const int index[8] = {1, 0, 7, 2, 6, 3, 4, 5};
        const D2D1_RECT_F parts[8] = {
            {r.left, r.top, r.left + side - gap / 2, r.top + rowH},
            {r.left + side + gap / 2, r.top, r.right - side - gap / 2, r.top + rowH},
            {r.right - side + gap / 2, r.top, r.right, r.top + rowH},
            {r.left, r.top + rowH + gap, r.left + side - gap / 2, r.bottom - rowH - gap},
            {r.right - side + gap / 2, r.top + rowH + gap, r.right, r.bottom - rowH - gap},
            {r.left, r.bottom - rowH, r.left + side - gap / 2, r.bottom},
            {r.left + side + gap / 2, r.bottom - rowH, r.right - side - gap / 2, r.bottom},
            {r.right - side + gap / 2, r.bottom - rowH, r.right, r.bottom},
        };
        for (int k = 0; k < 8; ++k) {
            const int dent = std::clamp(p.dents[index[k]], 0, 2);
            const Rgba col = dent == 0 ? Rgba{1, 1, 1, 0.16f} : dent == 1 ? c::kWarn : c::kBad;
            cv.fill(parts[k], col, 10);
        }
        // The cabin.
        cv.outline({r.left + side + gap * 1.5f, r.top + rowH + gap * 1.5f, r.right - side - gap * 1.5f, r.bottom - rowH - gap * 1.5f},
                   {1, 1, 1, 0.18f}, 2, 8);
        // Rear wing, or its outline flashing when it's gone.
        const D2D1_RECT_F wing{r.left - 6, r.bottom + 10, r.right + 6, r.bottom + 22};
        if (p.partDetached) {
            if (std::fmod(now * 2, 1.0) < 0.6) cv.outline(wing, c::kBad, 2, 4);
        } else {
            cv.fill(wing, {1, 1, 1, 0.16f}, 4);
        }
        // Wheels: suspension damage when the game tells it, red outline when off, yellow when flat.
        const float ww = 26, wh = h * 0.2f;
        for (int i = 0; i < 4; ++i) {
            const bool left = i % 2 == 0, front = i < 2;
            const float x = left ? r.left - ww - 8 : r.right + 8;
            const float y = front ? r.top + rowH * 0.35f : r.bottom - rowH * 0.35f - wh;
            const D2D1_RECT_F wr{x, y, x + ww, y + wh};
            const sim::Wheel& wheel = p.wheels[i];
            if (wheel.detached) {
                cv.outline(wr, c::kBad, 2, 6);
                continue;
            }
            const float k = p.suspensionDamage[i];
            cv.fill(wr, k >= 0 ? damageColor(k).withAlpha(0.85f) : Rgba{1, 1, 1, 0.35f}, 6);
            if (wheel.flat) cv.outline(wr, c::kWarn, 3, 6);
        }
    }

    WidgetInfo m_info;
};

}  // namespace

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
