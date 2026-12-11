#include "widgets/widgetspanel.h"

#include "widgets/canvas.h"

#include <algorithm>
#include <cwchar>

namespace pd {

namespace {
// Layout in canvas pixels (the same grid as the Settings sheet).
constexpr float kTabTop = 28, kTabBottom = 108, kTabLeft = 40, kTabW = 215, kTabGap = 10;
constexpr WidgetsControl kTabControls[] = {WidgetsControl::TabWidgets, WidgetsControl::TabPresets, WidgetsControl::TabPlugins};
constexpr const wchar_t* kTabLabels[] = {L"Widgets", L"Presets", L"Plugins"};
constexpr WidgetsTab kTabTabs[] = {WidgetsTab::Widgets, WidgetsTab::Presets, WidgetsTab::Plugins};
constexpr D2D1_RECT_F kCloseRect{1480, 28, 1560, 108};
constexpr D2D1_RECT_F kBackRect{40, 28, 290, 108};
constexpr D2D1_RECT_F kTitleRect{320, 28, 1440, 108};
constexpr float kLabelLeft = 60, kChoiceLeft = 470, kRight = 1540;
constexpr float kChoiceH = 72, kChoiceGap = 8, kRowH = 110;
constexpr float kSwitchW = 120, kSwitchH = 64;

// Widgets list.
constexpr float kWlTop = 150, kWlBottom = 880, kWlPitch = 92, kWlRowH = 82;
constexpr D2D1_RECT_F kHintRect{60, 895, 1540, 990};

// A widget's page.
constexpr D2D1_RECT_F kDescRect{60, 140, 1540, 200};
constexpr float kWAnchor = 260, kWOpacity = 370, kWLocked = 480, kWOption0 = 590, kWOptionPitch = 110;
constexpr D2D1_RECT_F kResetRect{60, 885, 520, 975};
constexpr D2D1_RECT_F kResetNote{550, 885, 1540, 975};

// Presets.
constexpr float kPStyle = 190, kPGaze = 300, kPGame = 410;
constexpr D2D1_RECT_F kPresetsTitle{60, 470, 800, 550};
constexpr D2D1_RECT_F kPresetNew{1180, 470, 1540, 550};
constexpr D2D1_RECT_F kConfirmText{60, 470, 1050, 550};
constexpr D2D1_RECT_F kConfirmRect{1080, 470, 1300, 550};
constexpr D2D1_RECT_F kCancelRect{1320, 470, 1540, 550};
constexpr float kPlTop = 570, kPlBottom = 975, kPlPitch = 86, kPlRowH = 76;

// New preset.
constexpr D2D1_RECT_F kNewTitle{60, 150, 1540, 230};
constexpr D2D1_RECT_F kFieldRect{60, 250, 1540, 350};
constexpr D2D1_RECT_F kFieldNote{60, 362, 1540, 470};
constexpr D2D1_RECT_F kCreateRect{60, 840, 480, 940};
constexpr D2D1_RECT_F kNameCancelRect{500, 840, 920, 940};

// Plugins.
constexpr float kGlTop = 150, kGlBottom = 740, kGlPitch = 120, kGlRowH = 110;
constexpr D2D1_RECT_F kPluginNote{60, 752, 1540, 850};
constexpr D2D1_RECT_F kImportRect{60, 870, 560, 960};
constexpr D2D1_RECT_F kRescanRect{580, 870, 960, 960};
constexpr D2D1_RECT_F kMessageRect{990, 860, 1540, 975};
constexpr D2D1_RECT_F kRemoveText{60, 870, 1050, 960};
constexpr D2D1_RECT_F kRemoveRect{1080, 870, 1300, 960};
constexpr D2D1_RECT_F kRemoveCancel{1320, 870, 1540, 960};

// Import.
constexpr float kIlTop = 150, kIlBottom = 740, kIlPitch = 86, kIlRowH = 76;
constexpr D2D1_RECT_F kImportNote{60, 752, 1540, 860};
constexpr D2D1_RECT_F kImportMessage{60, 870, 1540, 975};

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.92f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kTextOff{0.62f, 0.66f, 0.74f, 0.45f};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kGood{0.45f, 0.85f, 0.58f, 1};
const D2D1_COLOR_F kWarn{1.0f, 0.80f, 0.45f, 1};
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
D2D1_RECT_F trashRect(const D2D1_RECT_F& row) { return {row.right - 100, row.top + 6, row.right - 20, row.bottom - 6}; }
bool gameEnabled(const WidgetsPanel::State& s) { return !s.gameName.empty() || s.gameLinked; }
}  // namespace

bool WidgetsPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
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
    m_fieldFormat = m_surface.makeTextFormat(44, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    for (IDWriteTextFormat* f : {m_listFormat.get(), m_detailFormat.get(), m_headFormat.get(), m_noteFormat.get()}) {
        winrt::com_ptr<IDWriteInlineObject> ellipsis;
        m_surface.dwrite()->CreateEllipsisTrimmingSign(f, ellipsis.put());
        f->SetTrimming(&trimming, ellipsis.get());
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    return true;
}

void WidgetsPanel::shutdown() { m_surface.shutdown(); }

float WidgetsPanel::maxScroll(const State& s) {
    auto over = [](size_t n, float pitch, float top, float bottom) { return std::max(0.0f, n * pitch - (bottom - top)); };
    if (s.tab == WidgetsTab::Widgets && s.view == WidgetsView::List) return over(s.widgets.size(), kWlPitch, kWlTop, kWlBottom);
    if (s.tab == WidgetsTab::Presets && s.view == WidgetsView::List) return over(s.presets.size(), kPlPitch, kPlTop, kPlBottom);
    if (s.tab == WidgetsTab::Plugins && s.view == WidgetsView::List) return over(s.plugins.size(), kGlPitch, kGlTop, kGlBottom);
    if (s.view == WidgetsView::Import) return over(s.imports.size(), kIlPitch, kIlTop, kIlBottom);
    return 0;
}

WidgetsHit WidgetsPanel::hitTest(float u, float v, const State& s) const {
    const float x = u * kWidth, y = v * kHeight;
    if (inside(kCloseRect, x, y)) return {WidgetsControl::Close};
    const bool subpage = s.view == WidgetsView::Widget || s.view == WidgetsView::Import;
    if (subpage) {
        if (inside(kBackRect, x, y)) return {WidgetsControl::Back};
    } else {
        for (int i = 0; i < 3; ++i) {
            if (inside(tabRect(i), x, y)) return {kTabControls[i]};
        }
    }
    auto choice = [&](float row, size_t count, WidgetsControl control, int base = 0) -> WidgetsHit {
        for (int i = 0; i < static_cast<int>(count); ++i) {
            if (inside(choiceRect(row, i, static_cast<int>(count)), x, y)) return {control, base + i};
        }
        return {};
    };
    switch (s.view) {
        case WidgetsView::List:
            if (s.tab == WidgetsTab::Widgets) {
                if (y < kWlTop || y > kWlBottom) break;
                for (int i = 0; i < static_cast<int>(s.widgets.size()); ++i) {
                    const D2D1_RECT_F r = listRow(kWlTop, kWlPitch, kWlRowH, i, s.scroll);
                    if (!inside(r, x, y)) continue;
                    return {x < 230 ? WidgetsControl::WidgetToggle : WidgetsControl::WidgetOpen, i};
                }
            } else if (s.tab == WidgetsTab::Presets) {
                if (auto h = choice(kPStyle, widgets::kStyleCount, WidgetsControl::Style); h.control != WidgetsControl::None) return h;
                if (inside(rowRect(kPGaze), x, y)) return {WidgetsControl::GazeDim};
                if (gameEnabled(s) && inside(rowRect(kPGame), x, y)) return {WidgetsControl::GameLink};
                if (s.deletePreset >= 0) {
                    if (inside(kConfirmRect, x, y)) return {WidgetsControl::Confirm};
                    if (inside(kCancelRect, x, y)) return {WidgetsControl::Cancel};
                } else if (inside(kPresetNew, x, y)) {
                    return {WidgetsControl::PresetNew};
                }
                if (y < kPlTop || y > kPlBottom) break;
                for (int i = 0; i < static_cast<int>(s.presets.size()); ++i) {
                    const D2D1_RECT_F r = listRow(kPlTop, kPlPitch, kPlRowH, i, s.scroll);
                    if (s.presets.size() > 1 && inside(trashRect(r), x, y)) return {WidgetsControl::PresetDelete, i};
                    if (inside(r, x, y)) return {WidgetsControl::PresetItem, i};
                }
            } else {
                if (s.removePlugin >= 0) {
                    if (inside(kRemoveRect, x, y)) return {WidgetsControl::Confirm};
                    if (inside(kRemoveCancel, x, y)) return {WidgetsControl::Cancel};
                } else {
                    if (inside(kImportRect, x, y)) return {WidgetsControl::Import};
                    if (inside(kRescanRect, x, y)) return {WidgetsControl::Rescan};
                }
                if (y < kGlTop || y > kGlBottom) break;
                for (int i = 0; i < static_cast<int>(s.plugins.size()); ++i) {
                    const D2D1_RECT_F r = listRow(kGlTop, kGlPitch, kGlRowH, i, s.scroll);
                    if (!inside(r, x, y)) continue;
                    if (s.plugins[i].removable && inside(trashRect(r), x, y)) return {WidgetsControl::PluginRemove, i};
                    return {WidgetsControl::PluginToggle, i};
                }
            }
            break;
        case WidgetsView::Widget: {
            if (auto h = choice(kWAnchor, 2, WidgetsControl::Anchor); h.control != WidgetsControl::None) return h;
            if (auto h = choice(kWOpacity, 4, WidgetsControl::Opacity); h.control != WidgetsControl::None) return h;
            if (inside(rowRect(kWLocked), x, y)) return {WidgetsControl::Locked};
            for (size_t k = 0; k < s.options.size() && k < 3; ++k) {
                const float row = kWOption0 + k * kWOptionPitch;
                if (auto h = choice(row, s.options[k].choices.size(), WidgetsControl::Option, static_cast<int>(k) * 16);
                    h.control != WidgetsControl::None) {
                    return h;
                }
            }
            if (inside(kResetRect, x, y)) return {WidgetsControl::ResetPlace};
            break;
        }
        case WidgetsView::NewPreset:
            if (inside(kCreateRect, x, y)) return {WidgetsControl::NameCreate};
            if (inside(kNameCancelRect, x, y)) return {WidgetsControl::NameCancel};
            break;
        case WidgetsView::Import:
            if (y < kIlTop || y > kIlBottom) break;
            for (int i = 0; i < static_cast<int>(s.imports.size()); ++i) {
                if (inside(listRow(kIlTop, kIlPitch, kIlRowH, i, s.scroll), x, y)) return {WidgetsControl::ImportItem, i};
            }
            break;
    }
    return {};
}

// ---- Drawing helpers -------------------------------------------------------------------------------------

void WidgetsPanel::drawText(const std::wstring& text, const D2D1_RECT_F& r, IDWriteTextFormat* format,
                            const D2D1_COLOR_F& color) {
    if (text.empty()) return;
    auto* brush = m_surface.brush();
    brush->SetColor(color);
    m_surface.d2d()->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, r, brush);
}

void WidgetsPanel::drawTab(const D2D1_RECT_F& r, WidgetsControl control, const wchar_t* label, bool active,
                           const State& s) {
    auto* brush = m_surface.brush();
    const bool hover = s.hover.control == control;
    if (active || hover) {
        brush->SetColor(active ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.28f} : D2D1_COLOR_F{1, 1, 1, 0.10f});
        m_surface.d2d()->FillRoundedRectangle({r, 24, 24}, brush);
    }
    drawText(label, r, m_tabFormat.get(), active ? kText : kTextDim);
}

void WidgetsPanel::drawButton(const D2D1_RECT_F& r, WidgetsControl control, const wchar_t* icon,
                              const std::wstring& label, bool on, const State& s, int index, bool enabled) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const bool hover = enabled && s.hover.control == control && s.hover.index == index;
    const bool pressed = enabled && s.pressed.control == control && s.pressed.index == index;
    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.08f};
    if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.38f : 0.28f};
    if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.55f};
    if (!enabled) fill = {1, 1, 1, 0.04f};
    brush->SetColor(fill);
    d2d->FillRoundedRectangle({r, 22, 22}, brush);
    const D2D1_COLOR_F color = enabled ? kText : kTextOff;
    if (!icon) {
        drawText(label, r, m_buttonFormat.get(), color);
        return;
    }
    if (label.empty()) {
        drawText(icon, r, m_iconFormat.get(), color);
        return;
    }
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

void WidgetsPanel::drawSwitch(const D2D1_RECT_F& r, bool on, bool enabled) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const float h = r.bottom - r.top, cy = (r.top + r.bottom) / 2;
    brush->SetColor(!enabled ? D2D1_COLOR_F{1, 1, 1, 0.08f} : on ? kAccent : D2D1_COLOR_F{1, 1, 1, 0.20f});
    d2d->FillRoundedRectangle({r, h / 2, h / 2}, brush);
    brush->SetColor(enabled ? D2D1_COLOR_F{1, 1, 1, 1} : D2D1_COLOR_F{0.6f, 0.62f, 0.66f, 1});
    const float kx = on ? r.right - h / 2 : r.left + h / 2;
    d2d->FillEllipse({{kx, cy}, h / 2 - 7, h / 2 - 7}, brush);
}

void WidgetsPanel::drawToggleRow(float y, WidgetsControl control, const wchar_t* label, bool on, const State& s,
                                 const std::wstring& note, bool enabled) {
    if (enabled && s.hover.control == control) {
        m_surface.brush()->SetColor({1, 1, 1, 0.06f});
        m_surface.d2d()->FillRoundedRectangle({rowRect(y), 22, 22}, m_surface.brush());
    }
    drawText(label, {kLabelLeft, y - 40, kChoiceLeft - 20, y + 40}, m_labelFormat.get(), enabled ? kText : kTextDim);
    const D2D1_RECT_F r = switchRect(y);
    drawSwitch(r, on, enabled);
    drawText(note, {r.right + 40, y - 40, kRight, y + 40}, m_noteFormat.get(), kTextDim);
}

void WidgetsPanel::drawChoice(float y, WidgetsControl control, const std::wstring& label,
                              const std::vector<std::wstring>& choices, int selected, const State& s, int indexBase) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    drawText(label, {kLabelLeft, y - 40, kChoiceLeft - 20, y + 40}, m_labelFormat.get(), kText);
    const int n = static_cast<int>(choices.size());
    for (int i = 0; i < n; ++i) {
        const D2D1_RECT_F r = choiceRect(y, i, n);
        const bool on = i == selected;
        const bool hover = s.hover.control == control && s.hover.index == indexBase + i;
        const bool pressed = s.pressed.control == control && s.pressed.index == indexBase + i;
        D2D1_COLOR_F fill{1, 1, 1, hover ? 0.14f : 0.06f};
        if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.55f : 0.42f};
        if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.65f};
        brush->SetColor(fill);
        d2d->FillRoundedRectangle({r, 18, 18}, brush);
        drawText(choices[i], r, m_choiceFormat.get(), on ? kText : kTextDim);
    }
}

// ---- Pages -----------------------------------------------------------------------------------------------

void WidgetsPanel::drawWidgets(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    d2d->PushAxisAlignedClip({0, kWlTop, kWidth, kWlBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.widgets.size()); ++i) {
        const D2D1_RECT_F r = listRow(kWlTop, kWlPitch, kWlRowH, i, s.scroll);
        if (r.bottom < kWlTop || r.top > kWlBottom) continue;
        const Row& row = s.widgets[i];
        const bool hoverRow = (s.hover.control == WidgetsControl::WidgetOpen || s.hover.control == WidgetsControl::WidgetToggle) &&
                              s.hover.index == i;
        if (hoverRow) {
            brush->SetColor({1, 1, 1, 0.07f});
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        const float cy = (r.top + r.bottom) / 2;
        drawSwitch({60, cy - 30, 172, cy + 30}, row.on, true);
        drawText(row.name, {215, r.top, 900, r.bottom}, m_listFormat.get(), row.on ? kText : kTextDim);
        drawText(row.detail, {900, r.top, 1450, r.bottom}, m_detailFormat.get(), kTextDim);
        drawText(L"", {1470, r.top, 1540, r.bottom}, m_iconFormat.get(), kTextDim);  // ChevronRight
    }
    d2d->PopAxisAlignedClip();
    if (s.widgets.empty()) {
        drawText(L"No widgets: switch a plugin on in the Plugins tab.", {60, 170, 1540, 260}, m_paraFormat.get(), kTextDim);
    }
    drawText(L"Point at a widget and hold the trigger to move it. While holding: stick up / down changes its size, "
             L"left / right its distance. It turns to face you when you let go.",
             kHintRect, m_paraFormat.get(), kTextDim);
}

void WidgetsPanel::drawWidget(const State& s) {
    drawText(s.widgetDescription, kDescRect, m_paraFormat.get(), kTextDim);
    drawChoice(kWAnchor, WidgetsControl::Anchor, L"Stays", {L"In the cockpit", L"With your head"}, s.anchor, s);
    drawChoice(kWOpacity, WidgetsControl::Opacity, L"Opacity", {L"100%", L"85%", L"70%", L"50%"}, s.opacity, s);
    drawToggleRow(kWLocked, WidgetsControl::Locked, L"Locked", s.locked, s, L"Can't be grabbed by accident");
    for (size_t k = 0; k < s.options.size() && k < 3; ++k) {
        const auto& o = s.options[k];
        drawChoice(kWOption0 + k * kWOptionPitch, WidgetsControl::Option, o.label, o.choices, o.selected, s,
                   static_cast<int>(k) * 16);
    }
    drawButton(kResetRect, WidgetsControl::ResetPlace, L"", L"Reset position", false, s);  // Refresh
    drawText(L"Puts it back at its default spot, in front of where you look.", kResetNote, m_paraFormat.get(), kTextDim);
}

void WidgetsPanel::drawPresets(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    drawChoice(kPStyle, WidgetsControl::Style, L"Theme", {L"Minimal", L"Broadcast", L"Instrument", L"Float"}, s.style, s);
    drawToggleRow(kPGaze, WidgetsControl::GazeDim, L"Gaze dimming", s.gazeDim, s, L"Widgets you don't look at fade back");
    std::wstring note;
    if (!s.gameName.empty()) {
        note = s.gameLinked ? L"Switches to this preset when " + s.gameName + L" is in front" : L"Use this preset with " + s.gameName;
    } else if (s.gameLinked) {
        note = L"Used with " + s.linkedGame;
    } else {
        note = L"Start a game to link this preset to it";
    }
    drawToggleRow(kPGame, WidgetsControl::GameLink, L"For a game", s.gameLinked, s, note, gameEnabled(s));
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({40, 458, kWidth - 40.0f, 461}, brush);

    if (s.deletePreset >= 0 && s.deletePreset < static_cast<int>(s.presets.size())) {
        drawText(L"Delete “" + s.presets[s.deletePreset] + L"”?", kConfirmText, m_headFormat.get(), kWarn);
        drawButton(kConfirmRect, WidgetsControl::Confirm, nullptr, L"Delete", true, s);
        drawButton(kCancelRect, WidgetsControl::Cancel, nullptr, L"Cancel", false, s);
    } else {
        drawText(L"Presets", kPresetsTitle, m_headFormat.get(), kText);
        drawButton(kPresetNew, WidgetsControl::PresetNew, L"", L"New", false, s);  // Add
    }
    d2d->PushAxisAlignedClip({0, kPlTop, kWidth, kPlBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.presets.size()); ++i) {
        const D2D1_RECT_F r = listRow(kPlTop, kPlPitch, kPlRowH, i, s.scroll);
        if (r.bottom < kPlTop || r.top > kPlBottom) continue;
        const bool active = i == s.activePreset;
        const bool hover = s.hover.control == WidgetsControl::PresetItem && s.hover.index == i;
        const bool pressed = s.pressed.control == WidgetsControl::PresetItem && s.pressed.index == i;
        if (active || hover || pressed) {
            D2D1_COLOR_F fill = active ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, hover ? 0.34f : 0.26f}
                                       : D2D1_COLOR_F{1, 1, 1, 0.08f};
            if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.5f};
            brush->SetColor(fill);
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        if (active) drawText(L"", {r.left + 16, r.top, r.left + 76, r.bottom}, m_iconFormat.get(), {0.75f, 0.86f, 1, 1});
        drawText(s.presets[i], {r.left + 90, r.top, r.right - 120, r.bottom}, m_listFormat.get(), active ? kText : kTextDim);
        if (s.presets.size() > 1) {
            const bool hoverTrash = s.hover.control == WidgetsControl::PresetDelete && s.hover.index == i;
            const D2D1_RECT_F t = trashRect(r);
            if (hoverTrash) {
                brush->SetColor({kError.r, kError.g, kError.b, 0.25f});
                d2d->FillRoundedRectangle({t, 16, 16}, brush);
            }
            drawText(L"", t, m_iconFormat.get(), hoverTrash ? kError : kTextDim);  // Delete
        }
    }
    d2d->PopAxisAlignedClip();
}

void WidgetsPanel::drawNewPreset(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const std::wstring from = s.activePreset >= 0 && s.activePreset < static_cast<int>(s.presets.size())
                                  ? s.presets[s.activePreset]
                                  : L"";
    drawText(L"New preset, starting as a copy of “" + from + L"”", kNewTitle, m_headFormat.get(), kText);
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRoundedRectangle({kFieldRect, 20, 20}, brush);
    brush->SetColor({kAccent.r, kAccent.g, kAccent.b, 0.8f});
    d2d->DrawRoundedRectangle({kFieldRect, 20, 20}, brush, 3);
    const std::wstring shown = s.newName + (s.caret ? L"|" : L"");
    drawText(shown, {kFieldRect.left + 30, kFieldRect.top, kFieldRect.right - 30, kFieldRect.bottom}, m_fieldFormat.get(), kText);
    drawText(s.newNameNote, kFieldNote, m_paraFormat.get(), s.newNameError ? kError : kTextDim);
    drawButton(kCreateRect, WidgetsControl::NameCreate, L"", L"Create", true, s);
    drawButton(kNameCancelRect, WidgetsControl::NameCancel, nullptr, L"Cancel", false, s);
}

void WidgetsPanel::drawPlugins(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    d2d->PushAxisAlignedClip({0, kGlTop, kWidth, kGlBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.plugins.size()); ++i) {
        const D2D1_RECT_F r = listRow(kGlTop, kGlPitch, kGlRowH, i, s.scroll);
        if (r.bottom < kGlTop || r.top > kGlBottom) continue;
        const PluginItem& p = s.plugins[i];
        const bool hover = s.hover.control == WidgetsControl::PluginToggle && s.hover.index == i;
        if (hover) {
            brush->SetColor({1, 1, 1, 0.07f});
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        const float cy = (r.top + r.bottom) / 2;
        drawSwitch({60, cy - 30, 172, cy + 30}, p.on, true);
        drawText(p.name, {215, r.top + 8, 1000, cy + 4}, m_listFormat.get(), p.on ? kText : kTextDim);
        drawText(p.detail, {215, cy + 2, 1000, r.bottom - 6}, m_noteFormat.get(), kTextDim);
        const D2D1_COLOR_F statusColor = p.failed ? kError : p.running ? kGood : kTextDim;
        const float statusRight = p.removable ? 1440.0f : 1530.0f;
        drawText(p.status, {1000, r.top, statusRight, r.bottom}, m_detailFormat.get(), statusColor);
        if (p.removable) {
            const bool hoverTrash = s.hover.control == WidgetsControl::PluginRemove && s.hover.index == i;
            const D2D1_RECT_F t = trashRect(r);
            if (hoverTrash) {
                brush->SetColor({kError.r, kError.g, kError.b, 0.25f});
                d2d->FillRoundedRectangle({t, 16, 16}, brush);
            }
            drawText(L"", t, m_iconFormat.get(), hoverTrash ? kError : kTextDim);
        }
    }
    d2d->PopAxisAlignedClip();
    drawText(L"Plugins are programs that run on this PC while they're switched on. Install only plugins you trust. "
             L"To write one, see docs/plugins.md on GitHub.",
             kPluginNote, m_paraFormat.get(), kTextDim);
    if (s.removePlugin >= 0 && s.removePlugin < static_cast<int>(s.plugins.size())) {
        drawText(L"Remove “" + s.plugins[s.removePlugin].name + L"”?", kRemoveText, m_headFormat.get(), kWarn);
        drawButton(kRemoveRect, WidgetsControl::Confirm, nullptr, L"Remove", true, s);
        drawButton(kRemoveCancel, WidgetsControl::Cancel, nullptr, L"Cancel", false, s);
        return;
    }
    drawButton(kImportRect, WidgetsControl::Import, L"", L"Import", false, s);  // Download
    drawButton(kRescanRect, WidgetsControl::Rescan, L"", L"Rescan", false, s);  // Refresh
    drawText(s.message, kMessageRect, m_paraFormat.get(), s.messageError ? kError : kGood);
}

void WidgetsPanel::drawImport(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    d2d->PushAxisAlignedClip({0, kIlTop, kWidth, kIlBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.imports.size()); ++i) {
        const D2D1_RECT_F r = listRow(kIlTop, kIlPitch, kIlRowH, i, s.scroll);
        if (r.bottom < kIlTop || r.top > kIlBottom) continue;
        const bool hover = s.hover.control == WidgetsControl::ImportItem && s.hover.index == i;
        const bool pressed = s.pressed.control == WidgetsControl::ImportItem && s.pressed.index == i;
        if (hover || pressed) {
            brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.5f} : D2D1_COLOR_F{1, 1, 1, 0.08f});
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        const std::wstring& name = s.imports[i];
        const bool zip = name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".zip") == 0;
        drawText(zip ? L"" : L"", {r.left + 16, r.top, r.left + 76, r.bottom}, m_iconFormat.get(), kTextDim);
        drawText(name, {r.left + 90, r.top, r.right - 20, r.bottom}, m_listFormat.get(), kText);
    }
    d2d->PopAxisAlignedClip();
    if (s.imports.empty()) {
        drawText(L"No plugins in your Downloads folder.", {60, 170, 1540, 260}, m_paraFormat.get(), kTextDim);
    }
    drawText(L"Lists the .zip files and folders in Downloads that contain a plugin.json. Pick one to install it; "
             L"it starts switched off.",
             kImportNote, m_paraFormat.get(), kTextDim);
    drawText(s.message, kImportMessage, m_paraFormat.get(), s.messageError ? kError : kGood);
}

void WidgetsPanel::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();
    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);

    if (s.view == WidgetsView::Widget || s.view == WidgetsView::Import) {
        drawButton(kBackRect, WidgetsControl::Back, L"", L"Back", false, s);
        drawText(s.view == WidgetsView::Widget ? s.widgetName : L"Import a plugin", kTitleRect, m_headFormat.get(), kText);
    } else {
        for (int i = 0; i < 3; ++i) drawTab(tabRect(i), kTabControls[i], kTabLabels[i], s.tab == kTabTabs[i], s);
    }
    {
        const bool hover = s.hover.control == WidgetsControl::Close;
        const bool pressed = s.pressed.control == WidgetsControl::Close;
        brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.55f} : D2D1_COLOR_F{1, 1, 1, hover ? 0.16f : 0.08f});
        d2d->FillRoundedRectangle({kCloseRect, 24, 24}, brush);
        drawText(L"", kCloseRect, m_closeIconFormat.get(), hover ? kText : kTextDim);
    }
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({40, 128, kWidth - 40.0f, 131}, brush);

    switch (s.view) {
        case WidgetsView::List:
            if (s.tab == WidgetsTab::Widgets) drawWidgets(s);
            else if (s.tab == WidgetsTab::Presets) drawPresets(s);
            else drawPlugins(s);
            break;
        case WidgetsView::Widget: drawWidget(s); break;
        case WidgetsView::NewPreset: drawNewPreset(s); break;
        case WidgetsView::Import: drawImport(s); break;
    }
}

bool WidgetsPanel::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* WidgetsPanel::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
