// The System widgets that come with the overlay: frame rate, frame time, stability, the headset's Pimax
// settings, GPU, CPU, memory, a one-line summary, a clock and the session time. They show whenever the overlay
// is hidden, in a game or not. Each one only draws from the sys::Snapshot the overlay fills (system/sysdata.h).

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <vector>

#include "widgets/kit.h"

namespace pd::widgets {

namespace {
namespace c = colors;

using kit::fmt;
using kit::full;
using kit::pick;
using kit::px;
using kit::row;
const wchar_t* const kDash = L"–";

Rgba toneColor(int tone) {
    switch (tone) {
        case 0: return c::kGood;
        case 1: return c::kWarn;
        case 2: return c::kBad;
        default: return c::kFaint;
    }
}

// GPU temperatures: fine below 75 °C, warm to 85 °C, hot above.
Rgba gpuTempColor(float t) { return t < 0 ? c::kFaint : t < 75 ? c::kText : t < 85 ? c::kWarn : c::kBad; }

// CPUs run hotter by design: fine below 80 °C, warm to 90 °C, close to the limit above.
Rgba cpuTempColor(float t) { return t < 0 ? c::kFaint : t < 80 ? c::kText : t < 90 ? c::kWarn : c::kBad; }

std::wstring watts(float w) { return w < 0 ? std::wstring(kDash) : fmt(L"%.0f W", w); }

std::wstring percent(float v) { return v < 0 ? std::wstring(kDash) : fmt(L"%.0f%%", v); }

std::wstring duration(double seconds) {
    if (seconds < 0) return kDash;
    const long long s = static_cast<long long>(seconds);
    wchar_t buf[32];
    if (s >= 3600) {
        swprintf(buf, 32, L"%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60);
    } else {
        swprintf(buf, 32, L"%lld:%02lld", s / 60, s % 60);
    }
    return buf;
}

void eraseAll(std::wstring& s, const wchar_t* what) {
    const size_t n = wcslen(what);
    for (size_t at; (at = s.find(what)) != std::wstring::npos;) s.erase(at, n);
}

void trim(std::wstring& s) {
    while (!s.empty() && s.back() == L' ') s.pop_back();
    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    for (size_t at; (at = s.find(L"  ")) != std::wstring::npos;) s.erase(at, 1);
}

// "NVIDIA GeForce RTX 5080" -> "RTX 5080", "AMD Radeon RX 7900 XTX" -> "Radeon RX 7900 XTX".
std::wstring shortGpuName(std::wstring s) {
    for (const wchar_t* w : {L"NVIDIA ", L"GeForce ", L"AMD ", L"(TM)", L"(R)", L"Graphics"}) eraseAll(s, w);
    trim(s);
    return s;
}

// "AMD Ryzen 7 9800X3D 8-Core Processor" -> "Ryzen 7 9800X3D", "Intel(R) Core(TM) i9-14900K" -> "Core i9-14900K".
std::wstring shortCpuName(std::wstring s) {
    if (const size_t at = s.find(L" @"); at != std::wstring::npos) s.resize(at);
    for (const wchar_t* w : {L"(R)", L"(TM)", L"(tm)", L"AMD ", L"Intel ", L"Intel", L"Processor", L" CPU"}) eraseAll(s, w);
    // "8-Core", "16-Core", "Eight-Core"...
    if (const size_t at = s.find(L"-Core"); at != std::wstring::npos) {
        size_t start = s.rfind(L' ', at);
        start = start == std::wstring::npos ? 0 : start;
        s.erase(start, at + 5 - start);
    }
    trim(s);
    return s;
}

const sys::Snapshot& data(const DrawContext& ctx) {
    static const sys::Snapshot kEmpty;
    return ctx.system ? *ctx.system : kEmpty;
}

// What each theme shows: Minimal the main number(s) and no heading; Large the main numbers and what they mean,
// big; Standard the usual details; Detailed everything there is, packed tighter.

// A widget's main number with a word at its right end and a bar under it (GPU, CPU, memory).
float loadHeight(const Metrics& m) { return m.big * 0.85f * 1.2f + 22 * kit::scale(m); }

float loadBlock(Canvas& cv, float y, const std::wstring& value, bool known, const std::wstring& word, float fraction,
                const Rgba& barColor) {
    const Metrics& m = cv.metrics();
    const float k = kit::scale(m), x0 = m.pad, x1 = cv.width() - m.pad;
    const float size = m.big * 0.85f, h = size * 1.2f;
    cv.text(value, {x0, y, x1, y + h}, size, known ? c::kText : c::kFaint, Align::Left, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv.text(word, {x0, y, x1, y + h}, m.label * 0.9f, c::kDim, Align::Right, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
    cv.bar({x0, y + h + 2 * k, x1, y + h + 10 * k}, fraction, barColor, false, 4 * k);
    return y + loadHeight(m);
}

// Minimal: the main number on the left; on the right what it is, and one more number under that.
float bareHeight(const Metrics& m) { return m.big * 0.85f * 1.25f + m.pad * 1.2f; }

void barePair(Canvas& cv, const std::wstring& value, const Rgba& color, const std::wstring& name, const std::wstring& second,
              const Rgba& secondColor) {
    const Metrics& m = cv.metrics();
    const float x0 = m.pad, x1 = cv.width() - m.pad, h = cv.height();
    cv.text(value, {x0, 0, x1, h}, m.big * 0.85f, color, Align::Left, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const float nh = m.label * 1.25f, vh = m.value * 1.25f, top = (h - nh - vh) / 2;
    cv.text(name, {x0, top, x1, top + nh}, m.label, c::kDim, Align::Right, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv.text(second, {x0, top + nh, x1, top + nh + vh}, m.value, secondColor, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
}

int opt(const std::vector<int>& o, size_t i, int fallback) { return i < o.size() ? o[i] : fallback; }

// ---- FPS -------------------------------------------------------------------------------------------------

class FpsWidget : public Widget {
public:
    FpsWidget() {
        m_info = {"fps", L"FPS", L"Frames per second and frame time; green at the headset's refresh rate, \"SS\" while Smart Smoothing runs",
                  360, 150, 0.12f, -0.36f, 0.2f, 0.85f, false, 4,
                  {{"frametime", L"Frame time", {L"Show", L"Hide"}, 0}, {"refresh", L"Refresh rate", {L"Hide", L"Show"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const override {
        const Lay l = lay(metricsFor(style), options);
        width = px(l.w);
        height = px(l.h);
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& vr = data(ctx).vr;
        const Metrics& m = cv.metrics();
        const Lay l = lay(m, ctx.options);
        cv.plate(full(cv));
        const bool known = vr.fps > 0;
        const float w = cv.width(), h = cv.height();
        const float split = m.pad + l.number * 1.7f;
        cv.text(known ? fmt(L"%.0f", vr.fps) : kDash, {m.pad, 0, split, h}, l.number, known ? toneColor(vr.tone) : c::kFaint,
                Align::Right, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        const float x = split + m.pad * 0.6f, x1 = w - m.pad;
        if (m.detail == Detail::Bare) {
            // Smart Smoothing: the game runs at half rate and Pimax fills in the other frames.
            cv.text(vr.smoothing ? L"SS" : L"FPS", {x, 0, x1, h}, m.label * 1.1f, vr.smoothing ? c::kPurple : c::kDim, Align::Left,
                    Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            return;
        }
        const float lineH = l.side * 1.35f;
        const float top = l.frameTime ? h / 2 - lineH : h / 2 - lineH / 2;
        std::wstring label = L"FPS";
        if (l.refresh && vr.refreshHz > 0) label += L" / " + fmt(L"%.0f", vr.refreshHz);
        cv.text(label, {x, top, x1, top + lineH}, l.side, c::kDim, Align::Left, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (vr.smoothing) {
            const float tx = x + cv.measure(label, l.side, Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD) + l.side * 0.4f;
            const float th = l.side * 0.95f;
            kit::tag(cv, L"SS", {tx, top + (lineH - th) / 2, tx + th * 1.7f, top + (lineH + th) / 2}, c::kPurple);
        }
        if (l.frameTime) {
            cv.text(known ? fmt(L"%.1f ms", 1000.0 / vr.fps) : L"– ms", {x, top + lineH, x1, top + 2 * lineH}, l.side, c::kText,
                    Align::Left, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
    struct Lay {
        float number, side, w, h;
        bool frameTime, refresh;
    };
    static Lay lay(const Metrics& m, const std::vector<int>& o) {
        Lay l{};
        const bool bare = m.detail == Detail::Bare;
        l.number = m.big * 1.25f;
        l.side = m.value * 0.95f;
        l.frameTime = !bare && opt(o, 0, 0) == 0;
        l.refresh = !bare && (opt(o, 1, 0) == 1 || m.detail == Detail::Full);
        const float sideW = bare ? m.label * 2.6f : l.side * (l.refresh ? 6.0f : 4.6f);
        l.w = m.pad * 2 + l.number * 1.7f + m.pad * 0.6f + sideW;
        l.h = l.number * 1.2f + m.pad * 1.3f;
        return l;
    }
    WidgetInfo m_info;
};

// ---- Frame time graph ------------------------------------------------------------------------------------

class FrameTimeWidget : public Widget {
public:
    FrameTimeWidget() {
        m_info = {"frametime", L"Frame time graph",
                  L"The game's frame time over the last seconds against the headset's frame budget; Smart Smoothing in violet",
                  660, 280, 0.24f, 0.32f, 0.2f, 0.85f, false, 4, {{"span", L"Shows", {L"10 s", L"30 s", L"60 s"}, 1}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Lay l = lay(metricsFor(style), style);
        width = px(l.w);
        height = px(l.h);
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& vr = data(ctx).vr;
        const Metrics& m = cv.metrics();
        const Lay l = lay(m, cv.style());
        const float k = kit::scale(m);
        cv.plate(full(cv));
        std::wstring note;
        if (vr.fps > 0) {
            note = fmt(L"%.1f ms", 1000.0 / vr.fps);
            if (cv.shows(Detail::Normal)) note += L"  ·  " + fmt(L"%.0f fps", vr.fps);
        }
        cv.title(L"FRAME TIME", note, toneColor(vr.tone), Font::Number);
        const float spans[] = {10, 30, 60};
        const double span = spans[std::clamp(ctx.option(0), 0, 2)];
        const float top = m.top();
        const D2D1_RECT_F plot{m.pad, top, cv.width() - m.pad - l.column, top + l.plotH};
        const float budget = vr.refreshHz > 0 ? 1000.0f / vr.refreshHz : 1000.0f / 90;

        // Scale: twice the budget, more if the frames are slower than that.
        float worst = 0, sum = 0, over = 0, count = 0;
        const double end = vr.history.empty() ? 0 : vr.history.back().t;
        for (const auto& p : vr.history) {
            if (p.t < end - span || p.fps <= 0) continue;
            const float ms = 1000.0f / p.fps;
            worst = std::max(worst, ms);
            sum += ms;
            over += fpsTone(p.fps, vr.refreshHz) > 0 ? 1.0f : 0.0f;
            count += 1;
        }
        float topMs = budget * 2;
        if (worst > topMs * 0.95f) topMs = std::min(std::ceil(worst * 1.1f / budget) * budget, budget * 6);
        auto yOf = [&](float ms) { return plot.bottom - (plot.bottom - plot.top) * std::clamp(ms / topMs, 0.0f, 1.0f); };
        auto xOf = [&](double t) {
            return plot.left + (plot.right - plot.left) * static_cast<float>(std::clamp((t - (end - span)) / span, 0.0, 1.0));
        };

        // Budget line, labeled on the right (not in Minimal).
        const float by = yOf(budget);
        cv.line({plot.left, by}, {plot.right, by}, c::kDim.withAlpha(0.55f), 1.5f);
        cv.line({plot.left, plot.bottom}, {plot.right, plot.bottom}, c::kFaint, 1);
        if (l.column > 0) {
            const float ls = m.label * 0.85f;
            cv.text(fmt(L"%.1f", budget), {plot.right + 6, by - ls * 0.8f, cv.width() - m.pad + 8, by + ls * 0.8f}, ls, c::kDim,
                    Align::Left, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
            cv.text(fmt(L"%.0f", topMs), {plot.right + 6, plot.top - ls * 0.7f, cv.width() - m.pad + 8, plot.top + ls * 0.7f},
                    ls * 0.9f, c::kFaint, Align::Left, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
        }
        // Detailed: average, worst and how often over budget, under the graph.
        if (l.stats) {
            const float y = plot.bottom + 12 * k, third = (cv.width() - 2 * m.pad) / 3;
            const struct {
                const wchar_t* label;
                std::wstring value;
                Rgba color;
            } stats[] = {
                {L"Average", count > 0 ? fmt(L"%.1f ms", sum / count) : kDash, c::kText},
                {L"Worst", count > 0 ? fmt(L"%.1f ms", worst) : kDash, worst > budget * 1.5f ? c::kWarn : c::kText},
                {L"Over budget", count > 0 ? fmt(L"%.0f%%", 100 * over / count) : kDash, over > 0 ? c::kWarn : c::kText},
            };
            for (int i = 0; i < 3; ++i) {
                const float x = m.pad + third * i;
                row(cv, stats[i].label, stats[i].value, x, x + third - 30 * k, y, stats[i].color, 0.9f);
            }
        }

        if (vr.history.size() < 2) {
            cv.text(L"Waiting for frames…", plot, m.label, c::kFaint, Align::Center);
            return;
        }
        // The line, in runs of one color (green within budget, yellow / red over it), broken at gaps.
        // Each segment takes the color of the reading it leads to; segments of one color make one line.
        std::vector<D2D1_POINT_2F> run;
        int runTone = -1;
        const float lineW = std::max(2.0f, 3 * k);
        auto flush = [&] {
            if (run.size() >= 2) cv.polyline(run, toneColor(runTone), lineW);
            run.clear();
        };
        const FpsPoint* prev = nullptr;
        D2D1_POINT_2F prevPt{};
        for (size_t i = 0; i < vr.history.size(); ++i) {
            const FpsPoint& p = vr.history[i];
            if (p.t < end - span - 1) continue;
            if (p.fps <= 0) {
                flush();
                prev = nullptr;
                continue;
            }
            const D2D1_POINT_2F pt{xOf(p.t), yOf(1000.0f / p.fps)};
            if (prev && p.t - prev->t <= 1.5) {
                const int tone = fpsTone(p.fps, vr.refreshHz);
                if (tone != runTone || run.empty()) {
                    flush();
                    run.push_back(prevPt);
                    runTone = tone;
                }
                run.push_back(pt);
            } else {
                flush();  // a gap in the readings: the line breaks
            }
            // Smart Smoothing: a violet strip along the bottom.
            if (p.smoothing && i + 1 < vr.history.size()) {
                cv.fill({pt.x, plot.bottom + 3 * k, xOf(vr.history[i + 1].t), plot.bottom + 9 * k}, c::kPurple);
            }
            prev = &p;
            prevPt = pt;
        }
        flush();
    }

private:
    struct Lay {
        float w, h, plotH, column;
        bool stats;
    };
    static Lay lay(const Metrics& m, Style style) {
        Lay l{};
        const float k = kit::scale(m);
        l.w = pick(style, 660.0f, 600.0f, 760.0f, 460.0f);
        l.plotH = pick(style, 190.0f, 150.0f, 220.0f, 110.0f);
        l.column = m.detail == Detail::Bare ? 0 : m.label * 0.85f * 2.6f;
        l.stats = m.detail == Detail::Full;
        l.h = m.top() + l.plotH + 12 * k + (l.stats ? m.rowH : 0) + m.pad * 0.8f;
        return l;
    }
    WidgetInfo m_info;
};

// ---- Stability -------------------------------------------------------------------------------------------

class StabilityWidget : public Widget {
public:
    StabilityWidget() {
        m_info = {"stability", L"Frame rate stability",
                  L"Average, 1% low and lowest frame rate, time at full rate and with Smart Smoothing", 520, 330, 0.19f, 0.32f,
                  -0.06f, 0.85f, false, 1, {{"window", L"Over", {L"30 s", L"1 min"}, 1}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 520.0f, 480.0f, 600.0f, 400.0f));
        height = px(m.top() + numbersHeight(m) + rows(m) * rowBlock(m) + (rows(m) > 0 ? 12 * kit::scale(m) : 0) + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& vr = data(ctx).vr;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        cv.plate(full(cv));
        const double window = ctx.option(0) == 0 ? 30 : 60;
        FpsHistory history(window);
        for (const auto& p : vr.history) history.add(p.t, p.fps, p.smoothing);
        const double end = vr.history.empty() ? 0 : vr.history.back().t + 0.25;
        const FpsSummary s = history.summary(end, window, vr.refreshHz);
        std::wstring note = ctx.option(0) == 0 ? L"Last 30 s" : L"Last minute";
        if (cv.shows(Detail::Full) && s.valid && s.seconds < window - 1) note += fmt(L" · %.0f s so far", s.seconds);
        cv.title(L"STABILITY", note, c::kDim);
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        auto fps = [&](float v) { return s.valid ? fmt(L"%.0f", v) : std::wstring(kDash); };
        auto tone = [&](float v) { return s.valid ? toneColor(fpsTone(v, vr.refreshHz)) : c::kFaint; };
        // Three numbers across: average, 1% low, lowest.
        const float colW = (x1 - x0) / 3, size = m.big * 0.8f, numH = size * 1.2f;
        const struct {
            const wchar_t* label;
            float value;
        } cols[] = {{L"Average", s.average}, {L"1% low", s.low1}, {L"Lowest", s.minimum}};
        float y = m.top();
        for (int i = 0; i < 3; ++i) {
            const float cx = x0 + colW * i;
            cv.text(fps(cols[i].value), {cx, y, cx + colW - 10, y + numH}, size, tone(cols[i].value), Align::Left, Font::Number,
                    DWRITE_FONT_WEIGHT_SEMI_BOLD);
            cv.text(cols[i].label, {cx, y + numH, cx + colW - 10, y + numbersHeight(m)}, m.label * 0.9f, c::kDim, Align::Left,
                    Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        }
        if (rows(m) == 0) return;
        y += numbersHeight(m) + 6 * k;
        cv.separator(x0, x1, y);
        y += 6 * k;
        row(cv, L"At full rate", s.valid ? fmt(L"%.0f%%", s.fullRate * 100) : kDash, x0, x1, y,
            s.valid ? (s.fullRate >= 0.95f ? c::kGood : s.fullRate >= 0.8f ? c::kWarn : c::kBad) : c::kFaint);
        cv.bar({x0, y + m.rowH + 2 * k, x1, y + m.rowH + 8 * k}, s.valid ? s.fullRate : 0, c::kGood, false, 3 * k);
        if (rows(m) < 2) return;
        y += rowBlock(m);
        row(cv, vr.smoothingAvailable ? L"Smart Smoothing" : L"Smart Smoothing (unavailable)",
            s.valid ? fmt(L"%.0f%%", s.smoothing * 100) : kDash, x0, x1, y, s.valid && s.smoothing > 0 ? c::kPurple : c::kText);
        cv.bar({x0, y + m.rowH + 2 * k, x1, y + m.rowH + 8 * k}, s.valid ? s.smoothing : 0, c::kPurple, false, 3 * k);
    }

private:
    static float numbersHeight(const Metrics& m) { return m.big * 0.8f * 1.2f + m.label * 0.9f * 1.5f; }
    static float rowBlock(const Metrics& m) { return m.rowH + 14 * kit::scale(m); }
    static int rows(const Metrics& m) { return m.detail == Detail::Bare ? 0 : m.detail == Detail::Essential ? 1 : 2; }
    WidgetInfo m_info;
};

// ---- Headset ---------------------------------------------------------------------------------------------

class HeadsetWidget : public Widget {
public:
    HeadsetWidget() {
        m_info = {"headset", L"Headset", L"Refresh rate, Smart Smoothing, render quality, Quad Views, Center Rendering, EVO profile",
                  540, 380, 0.19f, -0.36f, -0.06f, 0.85f, false, 2, {}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 540.0f, 500.0f, 620.0f, 380.0f));
        height = px(m.top() + shown(m).size() * m.rowH + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = data(ctx);
        const auto& h = d.headset;
        const Metrics& m = cv.metrics();
        cv.plate(full(cv));
        cv.title(L"HEADSET", h.model, c::kDim);
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        const float refresh = d.vr.refreshHz > 0 ? d.vr.refreshHz : h.refreshHz;
        std::wstring ss = kDash;
        Rgba ssColor = c::kText;
        if (h.loaded || d.vr.smoothing) {
            if (d.vr.smoothing) {
                ss = L"Running";
                ssColor = c::kPurple;
            } else if (!d.vr.smoothingAvailable && h.loaded) {
                ss = L"Unavailable";
                ssColor = c::kDim;
            } else {
                ss = h.smartSmoothingOn ? L"On" : L"Off";
            }
        }
        auto value = [&](const std::wstring& v) { return h.loaded && !v.empty() ? v : std::wstring(kDash); };
        const struct {
            const wchar_t* label;
            std::wstring value;
            Rgba color;
        } rows[] = {
            {L"Refresh rate", refresh > 0 ? fmt(L"%.0f Hz", refresh) : kDash, c::kText},
            {L"Smart Smoothing", ss, ssColor},
            {L"Render quality", value(h.render), c::kText},
            {L"Quad Views", value(h.quadViews), c::kText},
            {L"Center Rendering", value(h.centerRendering), c::kText},
            {L"Profile", h.loaded ? (h.profile.empty() ? L"Global settings" : h.profile) : kDash, c::kText},
        };
        float y = m.top();
        for (const int i : shown(m)) {
            row(cv, rows[i].label, rows[i].value, x0, x1, y, rows[i].color, 0.93f);
            y += m.rowH;
        }
    }

private:
    // Which rows: refresh and Smart Smoothing; then render quality and the profile; then the rest.
    static std::vector<int> shown(const Metrics& m) {
        switch (m.detail) {
            case Detail::Bare: return {0, 1};
            case Detail::Essential: return {0, 1, 2, 5};
            default: return {0, 1, 2, 3, 4, 5};
        }
    }
    WidgetInfo m_info;
};

// ---- GPU -------------------------------------------------------------------------------------------------

class GpuWidget : public Widget {
public:
    GpuWidget() {
        m_info = {"gpu", L"GPU", L"Load, video memory, temperature, clock, power and fan of the headset's graphics card", 560, 330,
                  0.2f, 0.0f, 0.24f, 0.85f, false, 2, {}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        const float k = kit::scale(m);
        width = px(pick(style, 560.0f, 540.0f, 620.0f, 300.0f));
        switch (m.detail) {
            case Detail::Bare: height = px(bareHeight(m)); break;
            case Detail::Essential: height = px(m.top() + loadHeight(m) + 2 * m.rowH + kit::tail(m)); break;
            default: height = px(m.top() + loadHeight(m) + m.rowH + 16 * k + 2 * m.rowH + kit::tail(m)); break;
        }
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& g = data(ctx).gpu;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        cv.plate(full(cv));
        const std::wstring temp = g.tempC < 0 ? std::wstring(kDash) : fmt(L"%.0f°C", g.tempC);
        if (m.detail == Detail::Bare) {
            barePair(cv, percent(g.load), g.load < 0 ? c::kFaint : c::kText, L"GPU", temp, gpuTempColor(g.tempC));
            return;
        }
        cv.title(L"GPU", g.name.empty() ? L"" : shortGpuName(g.name), c::kDim);
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        float y = loadBlock(cv, m.top(), percent(g.load), g.load >= 0, L"load", g.load / 100, cv.accent());
        std::wstring vram = kDash;
        if (g.vramUsedGb >= 0 && g.vramTotalGb > 0) vram = fmt(L"%.1f", g.vramUsedGb) + fmt(L" / %.0f GB", g.vramTotalGb);
        else if (g.vramUsedGb >= 0) vram = fmt(L"%.1f GB", g.vramUsedGb);
        if (m.detail == Detail::Essential) {
            row(cv, L"Temperature", temp, x0, x1, y, gpuTempColor(g.tempC));
            row(cv, L"Video memory", vram, x0, x1, y + m.rowH, c::kText);
            return;
        }
        row(cv, L"Video memory", vram, x0, x1, y, c::kText, 0.93f);
        if (g.vramUsedGb >= 0 && g.vramTotalGb > 0) {
            const float f = g.vramUsedGb / g.vramTotalGb;
            cv.bar({x0, y + m.rowH + 2 * k, x1, y + m.rowH + 7 * k}, f, f > 0.92f ? c::kWarn : c::kDim, false, 3 * k);
        }
        y += m.rowH + 16 * k;
        // Two columns of details.
        const float mid = (x0 + x1) / 2, gap = 16 * k;
        row(cv, L"Temp", temp, x0, mid - gap, y, gpuTempColor(g.tempC), 0.93f);
        row(cv, L"Clock", g.clockMhz < 0 ? kDash : fmt(L"%.0f MHz", g.clockMhz), mid + gap, x1, y, c::kText, 0.93f);
        std::wstring power = g.powerW < 0 ? std::wstring(kDash) : fmt(L"%.0f W", g.powerW);
        if (cv.shows(Detail::Full) && g.powerW >= 0 && g.powerLimitW > 0) power = fmt(L"%.0f", g.powerW) + fmt(L" / %.0f W", g.powerLimitW);
        row(cv, L"Power", power, x0, mid - gap, y + m.rowH,
            g.powerW >= 0 && g.powerLimitW > 0 && g.powerW > g.powerLimitW * 0.97f ? c::kWarn : c::kText, 0.93f);
        row(cv, L"Fan", g.fanPercent < 0 ? kDash : fmt(L"%.0f%%", g.fanPercent), mid + gap, x1, y + m.rowH, c::kText, 0.93f);
    }

private:
    WidgetInfo m_info;
};

// ---- CPU -------------------------------------------------------------------------------------------------

class CpuWidget : public Widget {
public:
    CpuWidget() {
        m_info = {"cpu", L"CPU", L"Processor load, the busiest thread (games often wait on one), clock, power and temperature (with a "
                                  L"monitoring program running)", 560, 290, 0.2f,
                  0.0f, -0.04f, 0.85f, false, 2, {{"threads", L"Every thread", {L"Hide", L"Show"}, 0},
                                                  {"sensors", L"Temp and power", {L"Show", L"Hide"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 560.0f, 540.0f, 620.0f, 300.0f));
        if (m.detail == Detail::Bare) {
            height = px(bareHeight(m));
            return;
        }
        const bool threads = opt(options, 0, 0) == 1;
        height = px(m.top() + loadHeight(m) + (opt(options, 1, 0) == 0 ? 2 : 1) * m.rowH + (threads ? 140 * kit::scale(m) : 0) + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& cpu = data(ctx).cpu;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        cv.plate(full(cv));
        const float busiest = cpu.cores.empty() ? -1 : *std::max_element(cpu.cores.begin(), cpu.cores.end());
        const std::wstring clock = cpu.clockMhz < 0 ? std::wstring(kDash) : fmt(L"%.2f GHz", cpu.clockMhz / 1000.0);
        const std::wstring temp = cpu.tempC < 0 ? std::wstring(kDash) : fmt(L"%.0f°C", cpu.tempC);
        const bool sensors = ctx.option(1) == 0;
        if (m.detail == Detail::Bare) {
            barePair(cv, percent(cpu.load), cpu.load < 0 ? c::kFaint : c::kText, L"CPU",
                     sensors && cpu.tempC >= 0 ? temp : clock, sensors && cpu.tempC >= 0 ? cpuTempColor(cpu.tempC) : c::kText);
            return;
        }
        std::wstring name = cpu.name.empty() ? L"" : shortCpuName(cpu.name);
        if (cv.shows(Detail::Full) && !cpu.cores.empty()) {
            name += (name.empty() ? L"" : L" · ") + std::to_wstring(cpu.cores.size()) + L" threads";
        }
        cv.title(L"CPU", name, c::kDim);
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        float y = loadBlock(cv, m.top(), percent(cpu.load), cpu.load >= 0, L"load", cpu.load / 100, cv.accent());
        const Rgba busyColor = busiest >= 95 ? c::kWarn : c::kText;
        if (m.detail == Detail::Essential) {
            row(cv, L"Busiest thread", percent(busiest), x0, x1, y, busyColor);
            if (sensors) row(cv, L"Temperature", temp, x0, x1, y += m.rowH, cpuTempColor(cpu.tempC));
        } else {
            const float mid = (x0 + x1) / 2, gap = 16 * k;
            row(cv, L"Busiest thread", percent(busiest), x0, mid - gap, y, busyColor, 0.93f);
            row(cv, L"Clock", clock, mid + gap, x1, y, c::kText, 0.93f);
            if (sensors) {
                y += m.rowH;
                row(cv, L"Temp", temp, x0, mid - gap, y, cpuTempColor(cpu.tempC), 0.93f);
                row(cv, L"Power", watts(cpu.powerW), mid + gap, x1, y, cpu.powerW < 0 ? c::kFaint : c::kText, 0.93f);
            }
        }
        y += m.rowH;
        if (ctx.option(0) == 1 && !cpu.cores.empty()) {
            // One thin column per logical processor.
            const D2D1_RECT_F area{x0, y + 12 * k, x1, cv.height() - m.pad};
            const float n = static_cast<float>(cpu.cores.size());
            const float gap = std::clamp((area.right - area.left) / n * 0.25f, 2.0f, 8.0f);
            const float w = ((area.right - area.left) - gap * (n - 1)) / n;
            for (size_t i = 0; i < cpu.cores.size(); ++i) {
                const float x = area.left + i * (w + gap);
                const float v = cpu.cores[i];
                cv.bar({x, area.top, x + w, area.bottom}, v / 100, v >= 95 ? c::kWarn : cv.accent(), true, std::min(3.0f, w / 2));
            }
        }
    }

private:
    WidgetInfo m_info;
};

// ---- Power -----------------------------------------------------------------------------------------------

class PowerWidget : public Widget {
public:
    PowerWidget() {
        m_info = {"power", L"Power", L"What the CPU and graphics card draw together, and the energy used since you put the headset on",
                  520, 320, 0.19f, 0.32f, -0.24f, 0.85f, false, 2, {}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 520.0f, 500.0f, 600.0f, 300.0f));
        height = px(m.detail == Detail::Bare ? bareHeight(m) : m.top() + loadHeight(m) + rows(m) * m.rowH + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = data(ctx);
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        cv.plate(full(cv));
        const bool known = d.power.totalW >= 0;
        // Wh while that's easier to picture, then kWh.
        const std::wstring used = d.power.usedWh < 1000 ? fmt(L"%.0f Wh", d.power.usedWh) : fmt(L"%.2f kWh", d.power.usedWh / 1000);
        if (m.detail == Detail::Bare) {
            barePair(cv, watts(d.power.totalW), known ? c::kText : c::kFaint, L"Power", used, c::kText);
            return;
        }
        const bool cpu = d.cpu.powerW >= 0, gpu = d.gpu.powerW >= 0;
        cv.title(L"POWER", cpu && gpu ? L"CPU + GPU" : cpu ? L"CPU only" : gpu ? L"GPU only" : L"", c::kDim);
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        // The bar is split between the two, in the colors of the dots in front of their rows.
        const float share = known && d.power.totalW > 0 ? std::max(d.cpu.powerW, 0.0f) / d.power.totalW : 0.0f;
        float y = loadBlock(cv, m.top(), watts(d.power.totalW), known, L"now", known ? 1.0f : 0.0f, c::kPurple);
        const float barTop = m.top() + m.big * 0.85f * 1.2f + 2 * k;
        if (share > 0) cv.bar({x0, barTop, x0 + (x1 - x0) * share, barTop + 8 * k}, 1.0f, cv.accent(), false, 4 * k);
        const float dot = 10 * k, indent = dot + 10 * k;
        const auto part = [&](const wchar_t* label, float w, const Rgba& color) {
            const float cy = y + m.rowH / 2;
            cv.fill({x0, cy - dot / 2, x0 + dot, cy + dot / 2}, color, dot / 2);
            row(cv, label, watts(w), x0 + indent, x1, y, w < 0 ? c::kFaint : c::kText, 0.93f);
            y += m.rowH;
        };
        if (cv.shows(Detail::Normal)) {
            part(L"CPU", d.cpu.powerW, cv.accent());
            part(L"GPU", d.gpu.powerW, c::kPurple);
        }
        if (cv.shows(Detail::Full)) {
            row(cv, L"Peak", watts(d.power.peakW), x0, x1, y, d.power.peakW < 0 ? c::kFaint : c::kText, 0.93f);
            y += m.rowH;
        }
        row(cv, L"Used this session", used, x0, x1, y, c::kText, m.detail == Detail::Essential ? 1.0f : 0.93f);
    }

private:
    // Standard: CPU, GPU, used; Detailed adds the peak; Large only what was used.
    static int rows(const Metrics& m) { return m.detail == Detail::Full ? 4 : m.detail == Detail::Normal ? 3 : 1; }
    WidgetInfo m_info;
};

// ---- Memory ----------------------------------------------------------------------------------------------

class MemoryWidget : public Widget {
public:
    MemoryWidget() {
        m_info = {"memory", L"Memory", L"RAM in use and how much the game takes", 480, 230, 0.17f, 0.0f, -0.24f, 0.85f, false, 1, {}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 480.0f, 460.0f, 560.0f, 300.0f));
        height = px(m.detail == Detail::Bare ? bareHeight(m) : m.top() + loadHeight(m) + rows(m) * m.rowH + kit::tail(m));
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& mem = data(ctx).memory;
        const Metrics& m = cv.metrics();
        cv.plate(full(cv));
        const std::wstring used = mem.usedGb < 0 ? std::wstring(kDash) : fmt(L"%.1f", mem.usedGb);
        const std::wstring total = mem.totalGb > 0 ? fmt(L"of %.0f GB", mem.totalGb) : L"";
        if (m.detail == Detail::Bare) {
            barePair(cv, used, mem.usedGb < 0 ? c::kFaint : c::kText, L"RAM", mem.totalGb > 0 ? fmt(L"/ %.0f GB", mem.totalGb) : kDash,
                     c::kDim);
            return;
        }
        cv.title(L"MEMORY");
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        const float f = mem.totalGb > 0 && mem.usedGb >= 0 ? mem.usedGb / mem.totalGb : 0;
        float y = loadBlock(cv, m.top(), used, mem.usedGb >= 0, total, f, f > 0.9f ? c::kWarn : cv.accent());
        if (rows(m) >= 1) {
            const std::wstring game = mem.gameName.empty() ? L"Game" : mem.gameName;
            row(cv, game, mem.gameGb < 0 ? kDash : fmt(L"%.1f GB", mem.gameGb), x0, x1, y, mem.gameGb < 0 ? c::kFaint : c::kText, 0.93f);
            y += m.rowH;
        }
        if (rows(m) >= 2) {
            const bool known = mem.totalGb > 0 && mem.usedGb >= 0;
            row(cv, L"Free", known ? fmt(L"%.1f GB", mem.totalGb - mem.usedGb) : kDash, x0, x1, y, known ? c::kText : c::kFaint, 0.93f);
        }
    }

private:
    // Under the total: the game's share; in Detailed what's free too.
    static int rows(const Metrics& m) { return m.detail == Detail::Full ? 2 : m.detail == Detail::Normal ? 1 : 0; }
    WidgetInfo m_info;
};

// ---- Summary ---------------------------------------------------------------------------------------------

class SummaryWidget : public Widget {
public:
    SummaryWidget() {
        m_info = {"summary", L"Summary", L"One line: FPS, GPU, CPU and RAM, optionally what's holding the frame rate back", 960, 96,
                  0.3f, 0.0f, 0.42f, 0.9f, false, 2, {{"limit", L"What limits FPS", {L"Show", L"Hide"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>&, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        width = px(pick(style, 960.0f, 1040.0f, 1000.0f, 640.0f));
        height = px(m.value * 1.3f * 1.8f + m.pad);
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& d = data(ctx);
        const Metrics& m = cv.metrics();
        cv.plate(full(cv));
        struct Item {
            std::wstring label, value;
            Rgba color;
        };
        std::vector<Item> items;
        items.push_back({L"FPS", d.vr.fps > 0 ? fmt(L"%.0f", d.vr.fps) : kDash, d.vr.fps > 0 ? toneColor(d.vr.tone) : c::kFaint});
        std::wstring gpu = percent(d.gpu.load);
        if (cv.shows(Detail::Essential) && d.gpu.tempC >= 0) gpu += fmt(L"  %.0f°", d.gpu.tempC);
        items.push_back({L"GPU", gpu, gpuTempColor(d.gpu.tempC < 0 ? 0 : d.gpu.tempC)});
        if (cv.shows(Detail::Full)) {
            items.push_back({L"VRAM", d.gpu.vramUsedGb >= 0 ? fmt(L"%.1f GB", d.gpu.vramUsedGb) : kDash, c::kText});
        }
        items.push_back({L"CPU", percent(d.cpu.load), c::kText});
        if (cv.shows(Detail::Normal)) {
            items.push_back({L"RAM", d.memory.totalGb > 0 ? fmt(L"%.0f%%", 100 * d.memory.usedGb / d.memory.totalGb) : kDash, c::kText});
        }
        // What's limiting a game that misses the refresh rate: a GPU at full load, or one thread at full load.
        if (cv.shows(Detail::Essential) && ctx.option(0) == 0 && d.vr.game && d.vr.tone > 0 && !d.vr.smoothing) {
            const float busiest = d.cpu.cores.empty() ? -1 : *std::max_element(d.cpu.cores.begin(), d.cpu.cores.end());
            if (d.gpu.load >= 95) items.push_back({L"", L"GPU-bound", c::kWarn});
            else if (busiest >= 95 && d.gpu.load >= 0 && d.gpu.load < 85) items.push_back({L"", L"CPU-bound", c::kWarn});
        }
        // Each item as wide as its text, the room left over shared out between them.
        const float x0 = m.pad, x1 = cv.width() - m.pad, h = cv.height();
        const float valueSize = m.value * 1.3f, hintSize = m.label * 1.15f;
        struct Laid {
            float labelW, valueW;
        };
        std::vector<Laid> laid;
        float total = 0;
        for (const auto& it : items) {
            const bool hint = it.label.empty();
            const float lw = hint ? 0 : cv.measure(it.label, m.label, Font::Label, DWRITE_FONT_WEIGHT_NORMAL) + m.label * 0.4f;
            const float vw = cv.measure(it.value, hint ? hintSize : valueSize, hint ? Font::Label : Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            laid.push_back({lw, vw});
            total += lw + vw;
        }
        const float gap = std::max(m.pad, (x1 - x0 - total) / static_cast<float>(std::max<size_t>(items.size(), 1)));
        float x = x0 + gap / 2;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto& it = items[i];
            const bool hint = it.label.empty();
            if (i > 0) cv.fill({x - gap / 2 - 1, h * 0.3f, x - gap / 2 + 1, h * 0.7f}, c::kFaint);
            cv.text(it.label, {x, 0, x + laid[i].labelW, h}, m.label, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
            const float vx = x + laid[i].labelW;
            cv.text(it.value, {vx, 0, std::min(x1, vx + laid[i].valueW + 8), h}, hint ? hintSize : valueSize, it.color, Align::Left,
                    hint ? Font::Label : Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            x += laid[i].labelW + laid[i].valueW + gap;
        }
    }

private:
    WidgetInfo m_info;
};

// ---- Clock -----------------------------------------------------------------------------------------------

class ClockWidget : public Widget {
public:
    ClockWidget() {
        m_info = {"clock", L"Clock", L"The time, optionally with seconds and the date", 380, 140, 0.12f, 0.36f, 0.42f, 0.9f, false, 4,
                  {{"format", L"Format", {L"24 h", L"12 h"}, 0},
                   {"seconds", L"Seconds", {L"Hide", L"Show"}, 0},
                   {"date", L"Date", {L"Hide", L"Show"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const override {
        const Lay l = lay(metricsFor(style), options);
        width = px(l.w);
        height = px(l.h);
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const Metrics& m = cv.metrics();
        const Lay l = lay(m, ctx.options);
        cv.plate(full(cv));
        SYSTEMTIME t{};
        GetLocalTime(&t);
        const bool twelve = ctx.option(0) == 1, seconds = ctx.option(1) == 1, date = ctx.option(2) == 1;
        int hour = t.wHour;
        if (twelve) hour = hour % 12 == 0 ? 12 : hour % 12;
        wchar_t buf[64];
        if (seconds) swprintf(buf, 64, twelve ? L"%d:%02d:%02d" : L"%02d:%02d:%02d", hour, t.wMinute, t.wSecond);
        else swprintf(buf, 64, twelve ? L"%d:%02d" : L"%02d:%02d", hour, t.wMinute);
        const float w = cv.width();
        const float timeTop = m.pad * 0.5f, timeBottom = timeTop + l.size * 1.25f;
        cv.text(buf, {m.pad, timeTop, w - m.pad - l.ampm, timeBottom}, l.size, c::kText, Align::Center, Font::Number,
                DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (twelve) {
            cv.text(t.wHour < 12 ? L"AM" : L"PM", {w - m.pad - l.ampm, timeTop, w - m.pad, timeBottom}, m.label * 1.1f, c::kDim,
                    Align::Left, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        }
        if (date) {
            wchar_t text[96] = {};
            if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &t, nullptr, text, 96, nullptr)) {
                swprintf(text, 96, L"%04d-%02d-%02d", t.wYear, t.wMonth, t.wDay);
            }
            cv.text(text, {m.pad, cv.height() - l.dateH - m.pad * 0.4f, w - m.pad, cv.height() - m.pad * 0.4f}, m.label, c::kDim,
                    Align::Center, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
        }
    }

private:
    struct Lay {
        float size, ampm, dateH, w, h;
    };
    static Lay lay(const Metrics& m, const std::vector<int>& o) {
        Lay l{};
        const bool twelve = opt(o, 0, 0) == 1, seconds = opt(o, 1, 0) == 1, date = opt(o, 2, 0) == 1;
        l.size = m.big * 1.25f;
        l.ampm = twelve ? l.size * 0.7f : 0;
        l.dateH = date ? m.label * 1.8f : 0;
        l.w = 2 * m.pad + l.size * (seconds ? 4.4f : 2.9f) + l.ampm;
        l.h = l.size * 1.25f + m.pad + l.dateH;
        return l;
    }
    WidgetInfo m_info;
};

// ---- Session ---------------------------------------------------------------------------------------------

class SessionWidget : public Widget {
public:
    SessionWidget() {
        m_info = {"session", L"Session time", L"How long you've been in the headset and in this game, with a break reminder", 480, 210,
                  0.17f, -0.36f, 0.42f, 0.9f, false, 2,
                  {{"break", L"Break reminder", {L"Off", L"30 min", L"45 min", L"1 h", L"1.5 h", L"2 h"}, 0}}};
    }
    const WidgetInfo& info() const override { return m_info; }
    void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const override {
        const Metrics& m = metricsFor(style);
        const float k = kit::scale(m);
        width = px(pick(style, 480.0f, 460.0f, 560.0f, 280.0f));
        switch (m.detail) {
            case Detail::Bare: height = px(m.big * 0.7f * 1.3f + m.pad * 1.2f); break;
            case Detail::Essential: height = px(m.top() + m.rowH * 1.3f + kit::tail(m)); break;
            default:
                height = px(m.top() + m.rowH * 1.3f + 10 * k + m.rowH * 1.15f +
                            (m.detail == Detail::Full && opt(options, 0, 0) > 0 ? m.rowH : 0) + kit::tail(m));
                break;
        }
    }
    void draw(Canvas& cv, const DrawContext& ctx) override {
        const auto& s = data(ctx).session;
        const Metrics& m = cv.metrics();
        const float k = kit::scale(m);
        const int minutes[] = {0, 30, 45, 60, 90, 120};
        const int remind = minutes[std::clamp(ctx.option(0), 0, 5)];
        const bool due = remind > 0 && s.headsetSeconds >= remind * 60.0;
        cv.plate(full(cv));
        const float x0 = m.pad, x1 = cv.width() - m.pad;
        if (m.detail == Detail::Bare) {
            cv.text(L"In VR", {x0, 0, x1, cv.height()}, m.label, c::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            cv.text(duration(s.headsetSeconds), {x0, 0, x1, cv.height()}, m.big * 0.7f, due ? c::kWarn : c::kText, Align::Right,
                    Font::Number, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            return;
        }
        cv.title(L"SESSION", due ? L"Time for a break" : L"", c::kWarn);
        float y = m.top();
        row(cv, L"In the headset", duration(s.headsetSeconds), x0, x1, y, due ? c::kWarn : c::kText, 1.45f, m.rowH * 1.3f);
        if (m.detail == Detail::Essential) return;
        y += m.rowH * 1.3f + 5 * k;
        cv.separator(x0, x1, y);
        y += 5 * k;
        row(cv, s.game.empty() ? L"In a game" : s.game, s.gameSeconds < 0 ? kDash : duration(s.gameSeconds), x0, x1, y,
            s.gameSeconds < 0 ? c::kFaint : c::kText, 1.2f, m.rowH * 1.15f);
        y += m.rowH * 1.15f;
        if (m.detail == Detail::Full && remind > 0) {
            const double left = remind * 60.0 - std::max(0.0, s.headsetSeconds);
            row(cv, L"Break", left > 0 ? L"in " + duration(left) : L"now", x0, x1, y, left > 0 ? c::kDim : c::kWarn, 0.93f);
        }
    }

private:
    WidgetInfo m_info;
};

}  // namespace

std::vector<std::unique_ptr<Widget>> makeSystemWidgets() {
    std::vector<std::unique_ptr<Widget>> out;
    out.push_back(std::make_unique<FpsWidget>());
    out.push_back(std::make_unique<FrameTimeWidget>());
    out.push_back(std::make_unique<StabilityWidget>());
    out.push_back(std::make_unique<HeadsetWidget>());
    out.push_back(std::make_unique<GpuWidget>());
    out.push_back(std::make_unique<CpuWidget>());
    out.push_back(std::make_unique<PowerWidget>());
    out.push_back(std::make_unique<MemoryWidget>());
    out.push_back(std::make_unique<SummaryWidget>());
    out.push_back(std::make_unique<ClockWidget>());
    out.push_back(std::make_unique<SessionWidget>());
    return out;
}

}  // namespace pd::widgets
