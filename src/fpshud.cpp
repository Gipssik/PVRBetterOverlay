#include "fpshud.h"

namespace pd {

namespace {
// Two lines, flush with the side of the view the counter sits on; baselines in canvas pixels.
constexpr float kPad = 26, kGap = 10;
constexpr float kLine1 = 88, kLine2 = 130;
constexpr float kBadgeW = 64, kBadgeTop = 102, kBadgeBottom = 138;

const D2D1_COLOR_F kBackground{0.05f, 0.06f, 0.08f, 0.72f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.10f};
const D2D1_COLOR_F kTextDim{0.72f, 0.75f, 0.82f, 1};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kTones[] = {{0.42f, 0.90f, 0.56f, 1}, {1.0f, 0.78f, 0.30f, 1}, {1.0f, 0.44f, 0.40f, 1}};

// A laid-out piece of text: how wide it is and where its baseline sits, for placing runs side by side.
struct Run {
    winrt::com_ptr<IDWriteTextLayout> layout;
    float width = 0, baseline = 0;
};

Run measure(IDWriteFactory* dwrite, const std::wstring& text, IDWriteTextFormat* format) {
    Run r;
    dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, 1000, 200, r.layout.put());
    DWRITE_TEXT_METRICS m{};
    r.layout->GetMetrics(&m);
    r.width = m.width;
    DWRITE_LINE_METRICS line{};
    UINT32 lines = 0;
    r.layout->GetLineMetrics(&line, 1, &lines);
    r.baseline = line.baseline;
    return r;
}
}  // namespace

bool FpsHud::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_numberFormat = m_surface.makeTextFormat(80, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_unitFormat = m_surface.makeTextFormat(36, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_detailFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    for (auto* f : {m_numberFormat.get(), m_unitFormat.get(), m_detailFormat.get()}) {
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);  // laid out from the top, placed by baseline
    }
    m_badgeFormat = m_surface.makeTextFormat(24, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    return true;
}

void FpsHud::shutdown() { m_surface.shutdown(); }

void FpsHud::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();

    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 28, 28}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 27, 27}, brush, 3);

    auto* dwrite = m_surface.dwrite();
    // Where a line of the given width starts: against the left or the right edge.
    auto lineStart = [&](float width) { return s.alignRight ? kWidth - kPad - width : kPad; };
    auto drawRun = [&](const Run& r, float x, float baselineY, const D2D1_COLOR_F& color) {
        brush->SetColor(color);
        d2d->DrawTextLayout({x, baselineY - r.baseline}, r.layout.get(), brush);
    };

    // "90 FPS"
    const Run number = measure(dwrite, s.fps, m_numberFormat.get());
    const Run unit = measure(dwrite, L"FPS", m_unitFormat.get());
    float x = lineStart(number.width + kGap + unit.width);
    drawRun(number, x, kLine1, s.tone >= 0 && s.tone <= 2 ? kTones[s.tone] : kTextDim);
    drawRun(unit, x + number.width + kGap, kLine1, kTextDim);

    // "11.1 ms" with the Smart Smoothing badge on the side toward the middle of the view.
    const Run ms = measure(dwrite, s.frameTime, m_detailFormat.get());
    const float badge = s.smoothing ? kGap + kBadgeW : 0;
    x = lineStart(ms.width + badge);
    const float msX = s.alignRight ? x + badge : x;
    drawRun(ms, msX, kLine2, kTextDim);
    if (s.smoothing) {
        const float bx = s.alignRight ? x : x + ms.width + kGap;
        const D2D1_RECT_F r{bx, kBadgeTop, bx + kBadgeW, kBadgeBottom};
        brush->SetColor({kAccent.r, kAccent.g, kAccent.b, 0.85f});
        d2d->FillRoundedRectangle({r, 12, 12}, brush);
        brush->SetColor({1, 1, 1, 1});
        d2d->DrawText(L"SS", 2, m_badgeFormat.get(), r, brush);
    }
}

bool FpsHud::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* FpsHud::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
