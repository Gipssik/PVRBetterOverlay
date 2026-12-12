#include "windowspanel.h"

#include <algorithm>
#include <cwchar>

namespace pd {

namespace {
// Layout in canvas pixels (the same grid as the Widgets sheet).
constexpr float kTabTop = 28, kTabBottom = 108, kTabLeft = 40, kTabW = 300, kTabGap = 10;
constexpr WindowsControl kTabControls[] = {WindowsControl::TabAdded, WindowsControl::TabOpen};
constexpr const wchar_t* kTabLabels[] = {L"In VR", L"Add a window"};
constexpr WindowsTab kTabTabs[] = {WindowsTab::Added, WindowsTab::Open};
constexpr D2D1_RECT_F kCloseRect{1480, 28, 1560, 108};
constexpr D2D1_RECT_F kBackRect{40, 28, 290, 108};
constexpr D2D1_RECT_F kTitleRect{320, 28, 1440, 108};
constexpr float kLabelLeft = 60, kChoiceLeft = 470, kRight = 1540;
constexpr float kChoiceH = 72, kChoiceGap = 8, kRowH = 110;
constexpr float kSwitchW = 120, kSwitchH = 64;

// In VR.
constexpr float kAlTop = 150, kAlBottom = 820, kAlPitch = 92, kAlRowH = 82;
constexpr D2D1_RECT_F kHintRect{60, 838, 1540, 990};

// Add a window.
constexpr float kOlTop = 150, kOlBottom = 860, kOlPitch = 86, kOlRowH = 76;
constexpr D2D1_RECT_F kOpenNote{60, 875, 1540, 990};

// A window's page.
constexpr D2D1_RECT_F kDetailRect{60, 140, 1540, 200};
constexpr float kWPinned = 270, kWAnchor = 380, kWOpacity = 490;
constexpr D2D1_RECT_F kPageNote{60, 560, 1540, 830};
constexpr D2D1_RECT_F kResetRect{60, 870, 520, 960};
constexpr D2D1_RECT_F kShowRect{550, 870, 1050, 960};
constexpr D2D1_RECT_F kRemoveRect{1080, 870, 1540, 960};

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.92f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kTextOff{0.62f, 0.66f, 0.74f, 0.45f};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kGood{0.45f, 0.85f, 0.58f, 1};
const D2D1_COLOR_F kError{1.0f, 0.55f, 0.50f, 1};

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }
D2D1_RECT_F tabRect(int i) {
    const float left = kTabLeft + i * (kTabW + kTabGap);
    return {left, kTabTop, left + kTabW, kTabBottom};
}
D2D1_RECT_F rowRect(float y) { return {kLabelLeft - 20, y - kRowH / 2, kRight + 20, y + kRowH / 2}; }
D2D1_RECT_F switchRect(float y) { return {kChoiceLeft, y - kSwitchH / 2, kChoiceLeft + kSwitchW, y + kSwitchH / 2}; }
D2D1_RECT_F choiceRect(float y, int i, int count) {
    const float w = (kRight - kChoiceLeft - kChoiceGap * (count - 1)) / count;
    const float left = kChoiceLeft + i * (w + kChoiceGap);
    return {left, y - kChoiceH / 2, left + w, y + kChoiceH / 2};
}
D2D1_RECT_F listRow(float top, float pitch, float h, int i, float scroll) {
    const float t = top + i * pitch - scroll;
    return {40, t, 1560, t + h};
}
}  // namespace

bool WindowsPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_tabFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_labelFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_buttonFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_noteFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_iconFormat = m_surface.makeIconFormat(40);
    m_closeIconFormat = m_surface.makeIconFormat(34);
    m_listFormat = m_surface.makeTextFormat(36, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_detailFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_headFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    m_paraFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    m_choiceFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    for (IDWriteTextFormat* f : {m_listFormat.get(), m_detailFormat.get(), m_headFormat.get(), m_noteFormat.get()}) {
        winrt::com_ptr<IDWriteInlineObject> ellipsis;
        m_surface.dwrite()->CreateEllipsisTrimmingSign(f, ellipsis.put());
        f->SetTrimming(&trimming, ellipsis.get());
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    return true;
}

void WindowsPanel::shutdown() { m_surface.shutdown(); }

float WindowsPanel::maxScroll(const State& s) {
    auto over = [](size_t n, float pitch, float top, float bottom) { return std::max(0.0f, n * pitch - (bottom - top)); };
    if (s.view != WindowsView::List) return 0;
    return s.tab == WindowsTab::Added ? over(s.rows.size(), kAlPitch, kAlTop, kAlBottom)
                                      : over(s.open.size(), kOlPitch, kOlTop, kOlBottom);
}

WindowsHit WindowsPanel::hitTest(float u, float v, const State& s) const {
    const float x = u * kWidth, y = v * kHeight;
    if (inside(kCloseRect, x, y)) return {WindowsControl::Close};
    if (s.view == WindowsView::Window) {
        if (inside(kBackRect, x, y)) return {WindowsControl::Back};
        for (int i = 0; i < 2; ++i) {
            if (inside(choiceRect(kWAnchor, i, 2), x, y)) return {WindowsControl::Anchor, i};
        }
        for (int i = 0; i < 4; ++i) {
            if (inside(choiceRect(kWOpacity, i, 4), x, y)) return {WindowsControl::Opacity, i};
        }
        if (inside(rowRect(kWPinned), x, y)) return {WindowsControl::Pinned};
        if (inside(kResetRect, x, y)) return {WindowsControl::ResetPlace};
        if (s.present && inside(kShowRect, x, y)) return {WindowsControl::ShowOnDesktop};
        if (inside(kRemoveRect, x, y)) return {WindowsControl::Remove};
        return {};
    }
    for (int i = 0; i < 2; ++i) {
        if (inside(tabRect(i), x, y)) return {kTabControls[i]};
    }
    if (s.tab == WindowsTab::Added) {
        if (y < kAlTop || y > kAlBottom) return {};
        for (int i = 0; i < static_cast<int>(s.rows.size()); ++i) {
            if (!inside(listRow(kAlTop, kAlPitch, kAlRowH, i, s.scroll), x, y)) continue;
            return {x < 230 ? WindowsControl::RowPin : WindowsControl::RowOpen, i};
        }
    } else {
        if (y < kOlTop || y > kOlBottom) return {};
        for (int i = 0; i < static_cast<int>(s.open.size()); ++i) {
            if (!s.open[i].added && inside(listRow(kOlTop, kOlPitch, kOlRowH, i, s.scroll), x, y)) return {WindowsControl::OpenItem, i};
        }
    }
    return {};
}

// ---- Drawing helpers -------------------------------------------------------------------------------------

void WindowsPanel::drawText(const std::wstring& text, const D2D1_RECT_F& r, IDWriteTextFormat* format,
                            const D2D1_COLOR_F& color) {
    if (text.empty()) return;
    auto* brush = m_surface.brush();
    brush->SetColor(color);
    m_surface.d2d()->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, r, brush);
}

void WindowsPanel::drawTab(const D2D1_RECT_F& r, WindowsControl control, const wchar_t* label, bool active, const State& s) {
    auto* brush = m_surface.brush();
    const bool hover = s.hover.control == control;
    if (active || hover) {
        brush->SetColor(active ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.28f} : D2D1_COLOR_F{1, 1, 1, 0.10f});
        m_surface.d2d()->FillRoundedRectangle({r, 24, 24}, brush);
    }
    drawText(label, r, m_tabFormat.get(), active ? kText : kTextDim);
}

void WindowsPanel::drawButton(const D2D1_RECT_F& r, WindowsControl control, const wchar_t* icon, const std::wstring& label,
                              bool on, const State& s, bool enabled, bool danger) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const bool hover = enabled && s.hover.control == control;
    const bool pressed = enabled && s.pressed.control == control;
    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.08f};
    if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.38f : 0.28f};
    if (danger && hover) fill = {kError.r, kError.g, kError.b, 0.28f};
    if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.55f};
    if (!enabled) fill = {1, 1, 1, 0.04f};
    brush->SetColor(fill);
    d2d->FillRoundedRectangle({r, 22, 22}, brush);
    const D2D1_COLOR_F color = !enabled ? kTextOff : danger && hover ? kError : kText;
    winrt::com_ptr<IDWriteTextLayout> layout;
    m_surface.dwrite()->CreateTextLayout(label.c_str(), static_cast<UINT32>(label.size()), m_buttonFormat.get(), 2000, 100,
                                         layout.put());
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    const float iconW = 44, gap = 16, total = iconW + gap + m.width;
    const float left = (r.left + r.right - total) / 2;
    drawText(icon, {left, r.top, left + iconW, r.bottom}, m_iconFormat.get(), color);
    drawText(label, {left + iconW + gap - 1000 + m.width / 2, r.top, left + iconW + gap + 1000 + m.width / 2, r.bottom},
             m_buttonFormat.get(), color);
}

void WindowsPanel::drawSwitch(const D2D1_RECT_F& r, bool on, bool enabled) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const float h = r.bottom - r.top, cy = (r.top + r.bottom) / 2;
    brush->SetColor(!enabled ? D2D1_COLOR_F{1, 1, 1, 0.08f} : on ? kAccent : D2D1_COLOR_F{1, 1, 1, 0.20f});
    d2d->FillRoundedRectangle({r, h / 2, h / 2}, brush);
    brush->SetColor(enabled ? D2D1_COLOR_F{1, 1, 1, 1} : D2D1_COLOR_F{0.6f, 0.62f, 0.66f, 1});
    const float kx = on ? r.right - h / 2 : r.left + h / 2;
    d2d->FillEllipse({{kx, cy}, h / 2 - 7, h / 2 - 7}, brush);
}

void WindowsPanel::drawChoice(float y, WindowsControl control, const std::wstring& label, const std::vector<std::wstring>& choices,
                              int selected, const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    drawText(label, {kLabelLeft, y - 40, kChoiceLeft - 20, y + 40}, m_labelFormat.get(), kText);
    const int n = static_cast<int>(choices.size());
    for (int i = 0; i < n; ++i) {
        const D2D1_RECT_F r = choiceRect(y, i, n);
        const bool on = i == selected;
        const bool hover = s.hover.control == control && s.hover.index == i;
        const bool pressed = s.pressed.control == control && s.pressed.index == i;
        D2D1_COLOR_F fill{1, 1, 1, hover ? 0.14f : 0.06f};
        if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.55f : 0.42f};
        if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.65f};
        brush->SetColor(fill);
        d2d->FillRoundedRectangle({r, 18, 18}, brush);
        drawText(choices[i], r, m_choiceFormat.get(), on ? kText : kTextDim);
    }
}

// ---- Pages -----------------------------------------------------------------------------------------------

void WindowsPanel::drawAdded(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    d2d->PushAxisAlignedClip({0, kAlTop, kWidth, kAlBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.rows.size()); ++i) {
        const D2D1_RECT_F r = listRow(kAlTop, kAlPitch, kAlRowH, i, s.scroll);
        if (r.bottom < kAlTop || r.top > kAlBottom) continue;
        const Row& row = s.rows[i];
        const bool hoverRow = (s.hover.control == WindowsControl::RowOpen || s.hover.control == WindowsControl::RowPin) &&
                              s.hover.index == i;
        if (hoverRow) {
            brush->SetColor({1, 1, 1, 0.07f});
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        const float cy = (r.top + r.bottom) / 2;
        drawSwitch({60, cy - 30, 172, cy + 30}, row.pinned, true);
        drawText(row.name, {215, r.top, 960, r.bottom}, m_listFormat.get(), row.present ? kText : kTextDim);
        drawText(row.detail, {960, r.top, 1450, r.bottom}, m_detailFormat.get(), kTextDim);
        drawText(L"", {1470, r.top, 1540, r.bottom}, m_iconFormat.get(), kTextDim);  // ChevronRight
    }
    d2d->PopAxisAlignedClip();
    if (s.rows.empty()) {
        drawText(L"No windows in VR yet. Pick one in “Add a window”, or point at a window on your monitors and pull it "
                 L"out with grip + trigger.",
                 {60, 170, 1540, 320}, m_paraFormat.get(), kTextDim);
    }
    drawText(L"The switch pins a window: it also shows while the overlay is hidden, over games. Point at a window to "
             L"get its bar: hold the trigger on the bar to move it (stick: size and distance), drag a corner to resize.",
             kHintRect, m_paraFormat.get(), kTextDim);
}

void WindowsPanel::drawOpen(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    d2d->PushAxisAlignedClip({0, kOlTop, kWidth, kOlBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.open.size()); ++i) {
        const D2D1_RECT_F r = listRow(kOlTop, kOlPitch, kOlRowH, i, s.scroll);
        if (r.bottom < kOlTop || r.top > kOlBottom) continue;
        const OpenRow& row = s.open[i];
        const bool hover = s.hover.control == WindowsControl::OpenItem && s.hover.index == i;
        const bool pressed = s.pressed.control == WindowsControl::OpenItem && s.pressed.index == i;
        if (hover || pressed) {
            brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.5f} : D2D1_COLOR_F{1, 1, 1, 0.08f});
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        // Add, or a check mark for the ones already in VR.
        drawText(row.added ? L"" : L"", {r.left + 16, r.top, r.left + 76, r.bottom}, m_iconFormat.get(),
                 row.added ? kGood : hover ? kText : kTextDim);
        drawText(row.title, {r.left + 90, r.top, 1150, r.bottom}, m_listFormat.get(), row.added ? kTextDim : kText);
        drawText(row.added ? L"In VR · " + row.exe : row.exe, {1150, r.top, r.right - 30, r.bottom}, m_detailFormat.get(), kTextDim);
    }
    d2d->PopAxisAlignedClip();
    if (s.open.empty()) drawText(L"No open windows found.", {60, 170, 1540, 260}, m_paraFormat.get(), kTextDim);
    drawText(s.message.empty() ? std::wstring(L"Windows open on this PC. Pick one to show it beside your screens.")
                               : s.message,
             kOpenNote, m_paraFormat.get(), s.message.empty() ? kTextDim : s.messageError ? kError : kGood);
}

void WindowsPanel::drawWindow(const State& s) {
    drawText(s.detail, kDetailRect, m_noteFormat.get(), kTextDim);
    if (s.hover.control == WindowsControl::Pinned) {
        m_surface.brush()->SetColor({1, 1, 1, 0.06f});
        m_surface.d2d()->FillRoundedRectangle({rowRect(kWPinned), 22, 22}, m_surface.brush());
    }
    drawText(L"Over games", {kLabelLeft, kWPinned - 40, kChoiceLeft - 20, kWPinned + 40}, m_labelFormat.get(), kText);
    const D2D1_RECT_F sw = switchRect(kWPinned);
    drawSwitch(sw, s.pinned, true);
    drawText(L"Pinned: also shows while the overlay is hidden", {sw.right + 40, kWPinned - 40, kRight, kWPinned + 40},
             m_noteFormat.get(), kTextDim);
    drawChoice(kWAnchor, WindowsControl::Anchor, L"Stays", {L"In place", L"With your head"}, s.anchor, s);
    drawChoice(kWOpacity, WindowsControl::Opacity, L"Opacity", {L"100%", L"85%", L"70%", L"50%"}, s.opacity, s);
    drawText(L"Click it with the laser like your screens while the overlay is shown; it comes to the front on the "
             L"desktop. In a game, the game gets the keyboard back when you hide the overlay. Pinned windows can't be "
             L"clicked over a game until you show the overlay.",
             kPageNote, m_paraFormat.get(), kTextDim);
    drawButton(kResetRect, WindowsControl::ResetPlace, L"", L"Reset position", false, s);  // Refresh
    drawButton(kShowRect, WindowsControl::ShowOnDesktop, L"", L"Show on desktop", false, s, s.present);  // TVMonitor
    drawButton(kRemoveRect, WindowsControl::Remove, L"", L"Remove from VR", false, s, true, true);  // Cancel
}

void WindowsPanel::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();
    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);

    if (s.view == WindowsView::Window) {
        drawButton(kBackRect, WindowsControl::Back, L"", L"Back", false, s);  // Back
        drawText(s.title, kTitleRect, m_headFormat.get(), kText);
    } else {
        for (int i = 0; i < 2; ++i) drawTab(tabRect(i), kTabControls[i], kTabLabels[i], s.tab == kTabTabs[i], s);
    }
    {
        const bool hover = s.hover.control == WindowsControl::Close;
        const bool pressed = s.pressed.control == WindowsControl::Close;
        brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.55f} : D2D1_COLOR_F{1, 1, 1, hover ? 0.16f : 0.08f});
        d2d->FillRoundedRectangle({kCloseRect, 24, 24}, brush);
        drawText(L"", kCloseRect, m_closeIconFormat.get(), hover ? kText : kTextDim);
    }
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({40, 128, kWidth - 40.0f, 131}, brush);

    if (s.view == WindowsView::Window) drawWindow(s);
    else if (s.tab == WindowsTab::Added) drawAdded(s);
    else drawOpen(s);
}

bool WindowsPanel::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* WindowsPanel::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
