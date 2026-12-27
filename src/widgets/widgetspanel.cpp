#include "widgets/widgetspanel.h"

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace pd {

namespace {
// Layout in canvas pixels (the same grid as the Settings sheet).
constexpr D2D1_RECT_F kCloseRect{1480, 28, 1560, 108};
constexpr D2D1_RECT_F kBackRect{40, 28, 290, 108};
constexpr D2D1_RECT_F kTitleRect{320, 28, 1150, 108};
constexpr D2D1_RECT_F kHeaderButton{1160, 28, 1460, 108};  // Import / Rescan
constexpr D2D1_RECT_F kPluginSwitch{1340, 38, 1452, 98};
constexpr float kLabelLeft = 60, kChoiceLeft = 470, kRight = 1540;
constexpr float kChoiceH = 72, kChoiceGap = 8, kRowH = 110;
constexpr float kSwitchW = 120, kSwitchH = 64;

// The plugins, as cards in two columns.
constexpr float kPcTop = 150, kPcBottom = 990, kPcW = 750, kPcH = 220, kPcPitch = 240, kPcGap = 20;

// A plugin's page: tabs under the header, content below.
constexpr float kTabTop = 128, kTabBottom = 196, kTabLeft = 40, kTabW = 215, kTabGap = 10;
constexpr float kLine = 214;     // separator under the tabs
constexpr float kContent = 234;  // where a tab's content starts

// Widgets tab: cards in three columns, the hint below.
constexpr float kWcBottom = 920, kWcH = 300, kWcPitch = 316, kWcGap = 20;
constexpr D2D1_RECT_F kHintRect{60, 930, 1540, 990};

// A widget's page.
constexpr D2D1_RECT_F kDescRect{60, 140, 1540, 200};
constexpr float kWFirst = 260, kWPitch = 110;
constexpr float kWReset = 885, kWResetH = 90;
// With theme cards on top the rows start lower and sit closer; what doesn't fit scrolls.
constexpr float kWTop = 134, kWtTop = 200, kWtH = 246, kWtGap = 16, kWtPicH = 140;
constexpr float kWThemedFirst = 506, kWThemedPitch = 98;

// Look.
constexpr float kThTop = kContent, kThH = 330, kThGap = 20;
constexpr float kLBackground = 630, kLGaze = 735, kLAnchor = 840;
constexpr D2D1_RECT_F kLookNote{60, 895, 1540, 990};

// Presets.
constexpr float kPGame = 290;
constexpr float kPLine = 350;
constexpr D2D1_RECT_F kPresetsTitle{60, 370, 800, 450};
constexpr D2D1_RECT_F kPresetNew{1180, 370, 1540, 450};
constexpr D2D1_RECT_F kConfirmText{60, 370, 1050, 450};
constexpr D2D1_RECT_F kConfirmRect{1080, 370, 1300, 450};
constexpr D2D1_RECT_F kCancelRect{1320, 370, 1540, 450};
constexpr float kPlTop = 470, kPlBottom = 990, kPlPitch = 86, kPlRowH = 76;

// Settings.
constexpr float kSFirst = 300, kSPitch = 110;

// Shortcuts: a shortcut's name and fields, what it's for below; the note under them all.
constexpr float kScHeaderTop = 222, kScHeaderBottom = 272, kScTop = 284, kScBottom = 890, kScPitch = 200, kScRowH = 64;
constexpr float kScLeft[2] = {560, 950}, kScRight[2] = {930, 1540};
constexpr D2D1_RECT_F kScNote{60, 905, 1540, 985};

// About.
constexpr D2D1_RECT_F kAboutText{60, 250, 1540, 380};
constexpr float kARow0 = 400, kARowPitch = 60;
constexpr D2D1_RECT_F kAboutNote{60, 790, 1540, 860};
constexpr D2D1_RECT_F kRemoveRect{60, 880, 400, 970};
constexpr D2D1_RECT_F kRemoveText{60, 880, 1050, 970};
constexpr D2D1_RECT_F kRemoveYes{1080, 880, 1300, 970};
constexpr D2D1_RECT_F kRemoveNo{1320, 880, 1540, 970};

// New preset.
constexpr D2D1_RECT_F kNewTitle{60, 150, 1540, 230};
constexpr D2D1_RECT_F kFieldRect{60, 250, 1540, 350};
constexpr D2D1_RECT_F kFieldNote{60, 362, 1540, 470};
constexpr D2D1_RECT_F kCreateRect{60, 840, 480, 940};
constexpr D2D1_RECT_F kNameCancelRect{500, 840, 920, 940};

// Import.
constexpr float kIlTop = 150, kIlBottom = 740, kIlPitch = 86, kIlRowH = 76;
constexpr D2D1_RECT_F kImportNote{60, 752, 1540, 880};
constexpr D2D1_RECT_F kImportMessage{60, 888, 1540, 975};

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

D2D1_RECT_F pluginCard(int i, float scroll) {
    const float left = 40 + (i % 2) * (kPcW + kPcGap);
    const float top = kPcTop + (i / 2) * kPcPitch - scroll;
    return {left, top, left + kPcW, top + kPcH};
}
D2D1_RECT_F pluginCardSwitch(const D2D1_RECT_F& c) { return {c.right - 150, c.top + 28, c.right - 38, c.top + 88}; }

float widgetCardW() { return (1520 - 2 * kWcGap) / 3; }
D2D1_RECT_F widgetCard(int i, float scroll) {
    const float w = widgetCardW();
    const float left = 40 + (i % 3) * (w + kWcGap);
    const float top = kContent + (i / 3) * kWcPitch - scroll;
    return {left, top, left + w, top + kWcH};
}
D2D1_RECT_F widgetCardThumb(const D2D1_RECT_F& c) { return {c.left + 14, c.top + 14, c.right - 14, c.top + 190}; }
D2D1_RECT_F widgetCardSwitch(const D2D1_RECT_F& c) { return {c.left + 18, c.top + 206, c.left + 122, c.top + 258}; }

float themeCardW() { return (1520 - 3 * kThGap) / 4; }
D2D1_RECT_F themeCard(int i) {
    const float w = themeCardW();
    const float left = 40 + i * (w + kThGap);
    return {left, kThTop, left + w, kThTop + kThH};
}

// A widget's page: its rows (stays, opacity, locked, then the options), the reset button and the theme cards.
size_t optionRows(const WidgetsPanel::State& s) { return std::min<size_t>(s.options.size(), 3); }
float widgetRow(size_t i, const WidgetsPanel::State& s) {
    return (s.widgetThemes.empty() ? kWFirst + i * kWPitch : kWThemedFirst + i * kWThemedPitch) - s.scroll;
}
float resetTop(const WidgetsPanel::State& s) {
    const float below = widgetRow(2 + optionRows(s), s) + s.scroll + 62;
    return (s.widgetThemes.empty() ? kWReset : std::max(kWReset - 21, below)) - s.scroll;
}
D2D1_RECT_F resetRect(const WidgetsPanel::State& s) { return {60, resetTop(s), 520, resetTop(s) + kWResetH}; }
D2D1_RECT_F widgetThemeCard(int i, const WidgetsPanel::State& s) {
    const int n = static_cast<int>(s.widgetThemes.size());
    const float w = (1520 - (n - 1) * kWtGap) / n, left = 40 + i * (w + kWtGap), top = kWtTop - s.scroll;
    return {left, top, left + w, top + kWtH};
}

D2D1_RECT_F shortcutField(int row, int column, float scroll) {
    const float top = kScTop + row * kScPitch - scroll;
    return {kScLeft[column], top, kScRight[column], top + kScRowH};
}

float settingRow(size_t k, float scroll) { return kSFirst + k * kSPitch - scroll; }

int rowsOf(size_t n, size_t columns) { return static_cast<int>((n + columns - 1) / columns); }
}  // namespace

const wchar_t* widgetsTabName(WidgetsTab tab) {
    switch (tab) {
        case WidgetsTab::Widgets: return L"Widgets";
        case WidgetsTab::Look: return L"Look";
        case WidgetsTab::Presets: return L"Presets";
        case WidgetsTab::Settings: return L"Settings";
        case WidgetsTab::Shortcuts: return L"Shortcuts";
        case WidgetsTab::About: return L"About";
    }
    return L"";
}

bool WidgetsPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_tabFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_labelFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_buttonFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_noteFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_iconFormat = m_surface.makeIconFormat(40);
    m_closeIconFormat = m_surface.makeIconFormat(34);
    m_listFormat = m_surface.makeTextFormat(36, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_detailFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_headFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_cardTitleFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    m_paraFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    m_smallFormat = m_surface.makeTextFormat(26, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_smallFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    m_smallFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    m_choiceFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_fieldFormat = m_surface.makeTextFormat(44, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_keyFormat = m_surface.makeTextFormat(32, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_smallIconFormat = m_surface.makeIconFormat(26);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    for (IDWriteTextFormat* f : {m_listFormat.get(), m_detailFormat.get(), m_headFormat.get(), m_noteFormat.get(),
                                 m_cardTitleFormat.get(), m_keyFormat.get()}) {
        winrt::com_ptr<IDWriteInlineObject> ellipsis;
        m_surface.dwrite()->CreateEllipsisTrimmingSign(f, ellipsis.put());
        f->SetTrimming(&trimming, ellipsis.get());
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    for (IDWriteTextFormat* f : {m_smallFormat.get(), m_paraFormat.get()}) {
        winrt::com_ptr<IDWriteInlineObject> ellipsis;
        m_surface.dwrite()->CreateEllipsisTrimmingSign(f, ellipsis.put());
        f->SetTrimming(&trimming, ellipsis.get());
    }
    return true;
}

void WidgetsPanel::shutdown() {
    m_thumbs.clear();
    m_surface.shutdown();
}

float WidgetsPanel::maxScroll(const State& s) {
    auto over = [](float content, float top, float bottom) { return std::max(0.0f, content - (bottom - top)); };
    switch (s.view) {
        case WidgetsView::Plugins: return over(rowsOf(s.plugins.size(), 2) * kPcPitch - kPcGap, kPcTop, kPcBottom);
        case WidgetsView::Import: return over(s.imports.size() * kIlPitch, kIlTop, kIlBottom);
        case WidgetsView::Plugin:
            if (s.tab == WidgetsTab::Widgets) return over(rowsOf(s.widgets.size(), 3) * kWcPitch - kWcGap, kContent, kWcBottom);
            if (s.tab == WidgetsTab::Presets) return over(s.presets.size() * kPlPitch, kPlTop, kPlBottom);
            if (s.tab == WidgetsTab::Settings) return over(kSFirst - kContent + s.settings.size() * kSPitch - kSPitch / 2, kContent, 990);
            if (s.tab == WidgetsTab::Shortcuts) return over(s.shortcuts.size() * kScPitch, kScTop, kScBottom);
            return 0;
        case WidgetsView::Widget: return std::max(0.0f, resetTop(s) + s.scroll + kWResetH + 25 - kHeight);
        default: return 0;
    }
}

WidgetsHit WidgetsPanel::hitTest(float u, float v, const State& s) const {
    const float x = u * kWidth, y = v * kHeight;
    if (inside(kCloseRect, x, y)) return {WidgetsControl::Close};
    if (s.view != WidgetsView::Plugins && inside(kBackRect, x, y)) return {WidgetsControl::Back};
    auto choice = [&](float row, size_t count, WidgetsControl control, int base = 0) -> WidgetsHit {
        for (int i = 0; i < static_cast<int>(count); ++i) {
            if (inside(choiceRect(row, i, static_cast<int>(count)), x, y)) return {control, base + i};
        }
        return {};
    };
    switch (s.view) {
        case WidgetsView::Plugins:
            if (inside(kHeaderButton, x, y)) return {WidgetsControl::Import};
            if (y < kPcTop || y > kPcBottom) break;
            for (int i = 0; i < static_cast<int>(s.plugins.size()); ++i) {
                const D2D1_RECT_F c = pluginCard(i, s.scroll);
                if (!inside(c, x, y)) continue;
                const D2D1_RECT_F sw = pluginCardSwitch(c);
                if (inside({sw.left - 20, sw.top - 20, sw.right + 20, sw.bottom + 20}, x, y)) return {WidgetsControl::PluginToggle, i};
                return {WidgetsControl::PluginOpen, i};
            }
            break;
        case WidgetsView::Plugin: {
            if (inside({kPluginSwitch.left - 20, kPluginSwitch.top - 10, kPluginSwitch.right + 10, kPluginSwitch.bottom + 10}, x, y)) {
                return {WidgetsControl::PluginSwitch};
            }
            for (int i = 0; i < static_cast<int>(s.tabs.size()); ++i) {
                if (inside(tabRect(i), x, y)) return {WidgetsControl::Tab, static_cast<int>(s.tabs[i])};
            }
            switch (s.tab) {
                case WidgetsTab::Widgets:
                    if (y < kContent || y > kWcBottom) break;
                    for (int i = 0; i < static_cast<int>(s.widgets.size()); ++i) {
                        const D2D1_RECT_F c = widgetCard(i, s.scroll);
                        if (!inside(c, x, y)) continue;
                        const D2D1_RECT_F sw = widgetCardSwitch(c);
                        if (inside({sw.left - 14, sw.top - 10, sw.right + 14, sw.bottom + 14}, x, y)) return {WidgetsControl::WidgetToggle, i};
                        return {WidgetsControl::WidgetOpen, i};
                    }
                    break;
                case WidgetsTab::Look:
                    for (int i = 0; i < static_cast<int>(s.themes.size()); ++i) {
                        if (inside(themeCard(i), x, y)) return {WidgetsControl::Style, i};
                    }
                    if (auto h = choice(kLBackground, 2, WidgetsControl::Background); h.control != WidgetsControl::None) return h;
                    if (inside(rowRect(kLGaze), x, y)) return {WidgetsControl::GazeDim};
                    if (auto h = choice(kLAnchor, 2, WidgetsControl::AllAnchor); h.control != WidgetsControl::None) return h;
                    break;
                case WidgetsTab::Presets:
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
                    break;
                case WidgetsTab::Settings:
                    if (y < kContent) break;
                    for (size_t k = 0; k < s.settings.size(); ++k) {
                        if (auto h = choice(settingRow(k, s.scroll), s.settings[k].choices.size(), WidgetsControl::Setting,
                                            static_cast<int>(k) * 16);
                            h.control != WidgetsControl::None) {
                            return h;
                        }
                    }
                    break;
                case WidgetsTab::Shortcuts:
                    if (y < kScTop || y > kScBottom) break;
                    for (int i = 0; i < static_cast<int>(s.shortcuts.size()) * 2; ++i) {
                        const D2D1_RECT_F field = shortcutField(i / 2, i % 2, s.scroll);
                        if (!inside(field, x, y)) continue;
                        const bool capturing = s.captureRow == i / 2 && s.captureColumn == i % 2;
                        const bool clear = !capturing && !s.shortcuts[i / 2].keys[i % 2].empty() && inside(shortcutClear(field), x, y);
                        return {clear ? WidgetsControl::ShortcutClear : WidgetsControl::ShortcutField, i};
                    }
                    break;
                case WidgetsTab::About:
                    if (!s.removable) break;
                    if (s.removeConfirm) {
                        if (inside(kRemoveYes, x, y)) return {WidgetsControl::Confirm};
                        if (inside(kRemoveNo, x, y)) return {WidgetsControl::Cancel};
                    } else if (inside(kRemoveRect, x, y)) {
                        return {WidgetsControl::Remove};
                    }
                    break;
            }
            break;
        }
        case WidgetsView::Widget: {
            if (y < kWTop) break;
            for (int i = 0; i < static_cast<int>(s.widgetThemes.size()); ++i) {
                if (inside(widgetThemeCard(i, s), x, y)) return {WidgetsControl::WidgetStyle, i};
            }
            if (auto h = choice(widgetRow(0, s), 3, WidgetsControl::Anchor); h.control != WidgetsControl::None) return h;
            if (auto h = choice(widgetRow(1, s), 4, WidgetsControl::Opacity); h.control != WidgetsControl::None) return h;
            if (inside(rowRect(widgetRow(2, s)), x, y)) return {WidgetsControl::Locked};
            for (size_t k = 0; k < optionRows(s); ++k) {
                const float row = widgetRow(3 + k, s);
                if (auto h = choice(row, s.options[k].choices.size(), WidgetsControl::Option, static_cast<int>(k) * 16);
                    h.control != WidgetsControl::None) {
                    return h;
                }
            }
            if (inside(resetRect(s), x, y)) return {WidgetsControl::ResetPlace};
            break;
        }
        case WidgetsView::NewPreset:
            if (inside(kCreateRect, x, y)) return {WidgetsControl::NameCreate};
            if (inside(kNameCancelRect, x, y)) return {WidgetsControl::NameCancel};
            break;
        case WidgetsView::Import:
            if (inside(kHeaderButton, x, y)) return {WidgetsControl::Rescan};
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

void WidgetsPanel::card(const D2D1_RECT_F& r, bool hover, bool pressed, bool selected) {
    auto* brush = m_surface.brush();
    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.10f : 0.05f};
    if (selected) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.30f : 0.22f};
    if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.40f};
    brush->SetColor(fill);
    m_surface.d2d()->FillRoundedRectangle({r, 24, 24}, brush);
    if (selected) {
        brush->SetColor({kAccent.r, kAccent.g, kAccent.b, 0.9f});
        m_surface.d2d()->DrawRoundedRectangle({{r.left + 1.5f, r.top + 1.5f, r.right - 1.5f, r.bottom - 1.5f}, 23, 23}, brush, 3);
    }
}

void WidgetsPanel::drawTab(const D2D1_RECT_F& r, int index, const wchar_t* label, bool active, const State& s) {
    auto* brush = m_surface.brush();
    const bool hover = s.hover.control == WidgetsControl::Tab && s.hover.index == index;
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

// ---- Widget pictures -------------------------------------------------------------------------------------

void WidgetsPanel::prepareThumbnails(const State& s) {
    for (auto& [key, c] : m_thumbs) c.used = false;
    std::vector<const widgets::Thumbnail*> wanted;
    if (s.view == WidgetsView::Plugin && s.tab == WidgetsTab::Widgets) {
        for (int i = 0; i < static_cast<int>(s.widgets.size()); ++i) {
            const D2D1_RECT_F c = widgetCard(i, s.scroll);
            if (c.bottom >= kContent && c.top <= kWcBottom) wanted.push_back(&s.widgets[i].thumb);
        }
    }
    if (s.view == WidgetsView::Plugin && s.tab == WidgetsTab::Look) {
        for (const auto& t : s.themes) wanted.push_back(&t.thumb);
    }
    if (s.view == WidgetsView::Widget) {
        for (const auto& t : s.widgetThemes) wanted.push_back(&t.thumb);
    }
    auto* d2d = m_surface.d2d();
    winrt::com_ptr<ID2D1Image> target;
    bool switched = false;
    for (const widgets::Thumbnail* t : wanted) {
        if (t->key.empty() || t->width <= 0 || t->height <= 0 || !m_painter) continue;
        Cached& c = m_thumbs[t->key];
        c.used = true;
        if (c.bitmap && c.version == t->version && c.width == t->width && c.height == t->height) continue;
        if (!c.bitmap || c.width != t->width || c.height != t->height) {
            c.bitmap = nullptr;
            const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
                                                       D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (FAILED(d2d->CreateBitmap({static_cast<UINT32>(t->width), static_cast<UINT32>(t->height)}, nullptr, 0, &props,
                                         c.bitmap.put()))) {
                continue;
            }
            c.width = t->width;
            c.height = t->height;
        }
        if (!switched) {
            d2d->GetTarget(target.put());
            switched = true;
        }
        d2d->SetTarget(c.bitmap.get());
        d2d->BeginDraw();
        widgets::Canvas cv({d2d, m_surface.brush(), m_surface.dwrite(), static_cast<float>(t->width), static_cast<float>(t->height)});
        m_painter(t->key, cv);
        if (SUCCEEDED(d2d->EndDraw())) c.version = t->version;
    }
    if (switched) d2d->SetTarget(target.get());
    // Forget pictures nothing shows now.
    for (auto it = m_thumbs.begin(); it != m_thumbs.end();) {
        it = it->second.used ? std::next(it) : m_thumbs.erase(it);
    }
}

void WidgetsPanel::drawThumbnail(const widgets::Thumbnail& t, const D2D1_RECT_F& area) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    // A backdrop like a dim scene, so transparent themes show what they look like.
    brush->SetColor({0.20f, 0.23f, 0.28f, 1});
    d2d->FillRoundedRectangle({area, 16, 16}, brush);
    const auto it = m_thumbs.find(t.key);
    if (it == m_thumbs.end() || !it->second.bitmap) return;
    const float aw = area.right - area.left - 24, ah = area.bottom - area.top - 24;
    const float k = std::min(aw / t.width, ah / t.height);
    const float w = t.width * k, h = t.height * k;
    const float cx = (area.left + area.right) / 2, cy = (area.top + area.bottom) / 2;
    d2d->DrawBitmap(it->second.bitmap.get(), {cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2}, 1.0f,
                    D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
}

// ---- Pages -----------------------------------------------------------------------------------------------

void WidgetsPanel::drawPlugins(const State& s) {
    auto* d2d = m_surface.d2d();
    drawText(L"Plugins", {60, 28, 400, 108}, m_headFormat.get(), kText);
    drawText(s.message, {400, 28, 1140, 108}, m_noteFormat.get(), s.messageError ? kError : kGood);
    drawButton(kHeaderButton, WidgetsControl::Import, L"", L"Import", false, s);  // Download
    d2d->PushAxisAlignedClip({0, kPcTop - 4, kWidth, kPcBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.plugins.size()); ++i) {
        const D2D1_RECT_F c = pluginCard(i, s.scroll);
        if (c.bottom < kPcTop || c.top > kPcBottom) continue;
        const PluginCard& p = s.plugins[i];
        const bool hover = (s.hover.control == WidgetsControl::PluginOpen || s.hover.control == WidgetsControl::PluginToggle) &&
                           s.hover.index == i;
        const bool pressed = s.pressed.control == WidgetsControl::PluginOpen && s.pressed.index == i;
        card(c, hover, pressed);
        drawText(p.name, {c.left + 32, c.top + 24, c.right - 180, c.top + 90}, m_cardTitleFormat.get(), p.on ? kText : kTextDim);
        drawSwitch(pluginCardSwitch(c), p.on, true);
        drawText(p.description, {c.left + 32, c.top + 96, c.right - 32, c.top + 166}, m_smallFormat.get(), kTextDim);
        // The details on the left, the status (if any) in what's left on the right.
        const float statusW = p.status.empty() ? 0.0f : 250.0f;
        drawText(p.detail, {c.left + 32, c.top + 168, c.right - 32 - statusW - (statusW > 0 ? 20 : 0), c.bottom - 12},
                 m_noteFormat.get(), kTextDim);
        const D2D1_COLOR_F statusColor = p.failed ? kError : p.running ? kGood : kTextDim;
        if (statusW > 0) {
            drawText(p.status, {c.right - 32 - statusW, c.top + 168, c.right - 32, c.bottom - 12}, m_detailFormat.get(), statusColor);
        }
    }
    d2d->PopAxisAlignedClip();
}

void WidgetsPanel::drawPluginHeader(const State& s) {
    auto* brush = m_surface.brush();
    drawButton(kBackRect, WidgetsControl::Back, L"", L"Plugins", false, s);  // Back
    drawText(s.pluginName, kTitleRect, m_headFormat.get(), kText);
    drawText(s.pluginOn ? L"On" : L"Off", {1180, 28, 1320, 108}, m_detailFormat.get(), kTextDim);
    drawSwitch(kPluginSwitch, s.pluginOn, true);
    for (int i = 0; i < static_cast<int>(s.tabs.size()); ++i) {
        drawTab(tabRect(i), static_cast<int>(s.tabs[i]), widgetsTabName(s.tabs[i]), s.tab == s.tabs[i], s);
    }
    brush->SetColor({1, 1, 1, 0.08f});
    m_surface.d2d()->FillRectangle({40, kLine, kWidth - 40.0f, kLine + 3}, brush);
}

void WidgetsPanel::drawWidgets(const State& s) {
    auto* d2d = m_surface.d2d();
    d2d->PushAxisAlignedClip({0, kContent - 4, kWidth, kWcBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.widgets.size()); ++i) {
        const D2D1_RECT_F c = widgetCard(i, s.scroll);
        if (c.bottom < kContent || c.top > kWcBottom) continue;
        const WidgetCard& w = s.widgets[i];
        const bool hover = (s.hover.control == WidgetsControl::WidgetOpen || s.hover.control == WidgetsControl::WidgetToggle) &&
                           s.hover.index == i;
        const bool pressed = s.pressed.control == WidgetsControl::WidgetOpen && s.pressed.index == i;
        card(c, hover, pressed);
        drawThumbnail(w.thumb, widgetCardThumb(c));
        if (!w.on) {
            // Off: the picture fades back.
            m_surface.brush()->SetColor({0.07f, 0.08f, 0.11f, 0.55f});
            d2d->FillRoundedRectangle({widgetCardThumb(c), 16, 16}, m_surface.brush());
        }
        const D2D1_RECT_F sw = widgetCardSwitch(c);
        drawSwitch(sw, w.on, true);
        drawText(w.name, {sw.right + 20, c.top + 200, c.right - 56, c.top + 248}, m_listFormat.get(), w.on ? kText : kTextDim);
        drawText(w.detail, {sw.right + 20, c.top + 246, c.right - 20, c.bottom - 10}, m_noteFormat.get(), kTextDim);
        drawText(L"", {c.right - 60, c.top + 200, c.right - 12, c.top + 248}, m_iconFormat.get(), kTextDim);  // ChevronRight
    }
    d2d->PopAxisAlignedClip();
    drawText(s.pluginOn ? L"Point at a widget and hold the trigger to move it. While holding: stick up / down changes its size, "
                          L"left / right its distance."
                        : L"The plugin is off: switch it on (top right) to show its widgets.",
             kHintRect, m_paraFormat.get(), s.pluginOn ? kTextDim : kWarn);
}

void WidgetsPanel::drawWidget(const State& s) {
    auto* d2d = m_surface.d2d();
    d2d->PushAxisAlignedClip({0, kWTop, kWidth, kHeight}, D2D1_ANTIALIAS_MODE_ALIASED);
    drawText(s.widgetDescription, {kDescRect.left, kDescRect.top - s.scroll, kDescRect.right, kDescRect.bottom - s.scroll},
             m_paraFormat.get(), kTextDim);
    for (int i = 0; i < static_cast<int>(s.widgetThemes.size()); ++i) {
        drawThemeCard(widgetThemeCard(i, s), s.widgetThemes[i], i == s.widgetStyle, WidgetsControl::WidgetStyle, i, kWtPicH, s);
    }
    drawChoice(widgetRow(0, s), WidgetsControl::Anchor, L"Stays", {L"In place", L"In the game", L"With your head"}, s.anchor, s);
    drawChoice(widgetRow(1, s), WidgetsControl::Opacity, L"Opacity", {L"100%", L"85%", L"70%", L"50%"}, s.opacity, s);
    drawToggleRow(widgetRow(2, s), WidgetsControl::Locked, L"Locked", s.locked, s, L"Can't be grabbed by accident");
    for (size_t k = 0; k < optionRows(s); ++k) {
        const auto& o = s.options[k];
        drawChoice(widgetRow(3 + k, s), WidgetsControl::Option, o.label, o.choices, o.selected, s,
                   static_cast<int>(k) * 16);
    }
    const D2D1_RECT_F reset = resetRect(s);
    drawButton(reset, WidgetsControl::ResetPlace, L"", L"Reset position", false, s);  // Refresh
    drawText(L"Puts it back at its default spot, in front of where you look.", {550, reset.top, kRight, reset.bottom},
             m_paraFormat.get(), kTextDim);
    d2d->PopAxisAlignedClip();
}

// A theme pictured with a widget: the plugin's on the Look tab, a widget's own on its page.
void WidgetsPanel::drawThemeCard(const D2D1_RECT_F& c, const ThemeCard& t, bool selected, WidgetsControl control, int index,
                                 float picH, const State& s) {
    const bool hover = s.hover.control == control && s.hover.index == index;
    const bool pressed = s.pressed.control == control && s.pressed.index == index;
    card(c, hover, pressed, selected);
    const D2D1_RECT_F pic{c.left + 14, c.top + 14, c.right - 14, c.top + 14 + picH};
    if (!t.thumb.key.empty()) {
        drawThumbnail(t.thumb, pic);
    } else {
        m_surface.brush()->SetColor({0.20f, 0.23f, 0.28f, 1});
        m_surface.d2d()->FillRoundedRectangle({pic, 16, 16}, m_surface.brush());
        drawText(L"Aa", pic, m_tabFormat.get(), kTextDim);
    }
    const float y = pic.bottom + (picH > kWtPicH ? 10.0f : 0.0f);
    drawText(t.name, {c.left + 22, y, c.right - 22, y + 46}, m_listFormat.get(), selected ? kText : kTextDim);
    drawText(t.description, {c.left + 22, y + 46, c.right - 18, c.bottom - 4}, m_smallFormat.get(), kTextDim);
}

void WidgetsPanel::drawLook(const State& s) {
    for (int i = 0; i < static_cast<int>(s.themes.size()); ++i) {
        drawThemeCard(themeCard(i), s.themes[i], i == s.style, WidgetsControl::Style, i, 196, s);
    }
    drawChoice(kLBackground, WidgetsControl::Background, L"Background", {L"Panel", L"Transparent"}, s.transparent ? 1 : 0, s);
    drawToggleRow(kLGaze, WidgetsControl::GazeDim, L"Gaze dimming", s.gazeDim, s, L"Widgets you don't look at fade back");
    drawChoice(kLAnchor, WidgetsControl::AllAnchor, L"All widgets stay", {L"In place", L"In the game"}, s.allAnchor, s);
    drawText(s.drawsItself ? L"This plugin draws its widgets itself: it's told the theme and decides how to follow it."
                           : L"Each theme shows as much as it has room for: the same widget can be larger or smaller in "
                             L"another theme, in the same place. A widget can also have its own theme: tap it on the Widgets tab.",
             kLookNote, m_paraFormat.get(), kTextDim);
}

void WidgetsPanel::drawPresets(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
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
    d2d->FillRectangle({40, kPLine, kWidth - 40.0f, kPLine + 3}, brush);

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

void WidgetsPanel::drawSettings(const State& s) {
    auto* d2d = m_surface.d2d();
    d2d->PushAxisAlignedClip({0, kContent - 4, kWidth, 1000}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t k = 0; k < s.settings.size(); ++k) {
        const float y = settingRow(k, s.scroll);
        if (y < kContent - kSPitch || y > 1000 + kSPitch) continue;
        const auto& o = s.settings[k];
        drawChoice(y, WidgetsControl::Setting, o.label, o.choices, o.selected, s, static_cast<int>(k) * 16);
    }
    d2d->PopAxisAlignedClip();
}

void WidgetsPanel::drawShortcuts(const State& s) {
    drawShortcutHeader(m_surface, {kScLeft[0] + 10, kScHeaderTop, kScRight[0], kScHeaderBottom},
                       {kScLeft[1] + 10, kScHeaderTop, kScRight[1], kScHeaderBottom}, m_noteFormat.get());
    auto* d2d = m_surface.d2d();
    d2d->PushAxisAlignedClip({0, kScTop, kWidth, kScBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int row = 0; row < static_cast<int>(s.shortcuts.size()); ++row) {
        const ShortcutRow& r = s.shortcuts[row];
        const D2D1_RECT_F first = shortcutField(row, 0, s.scroll);
        if (first.top > kScBottom || first.top + kScPitch < kScTop) continue;
        drawText(r.name, {kLabelLeft, first.top, kScLeft[0] - 20, first.bottom}, m_keyFormat.get(), kText);
        for (int column = 0; column < 2; ++column) {
            const WidgetsHit field{WidgetsControl::ShortcutField, row * 2 + column}, clear{WidgetsControl::ShortcutClear, row * 2 + column};
            drawShortcutField(m_surface, shortcutField(row, column, s.scroll), r, column,
                              {s.captureRow == row && s.captureColumn == column, s.hover == field, s.pressed == field,
                               s.hover == clear, s.pressed == clear},
                              m_keyFormat.get(), m_smallIconFormat.get());
        }
        drawText(r.description, {kLabelLeft, first.bottom + 10, kRight, first.top + kScPitch - 14}, m_smallFormat.get(), kTextDim);
    }
    d2d->PopAxisAlignedClip();
    drawText(s.shortcutNote, kScNote, m_paraFormat.get(), s.shortcutNoteWarn ? kWarn : kTextDim);
}

void WidgetsPanel::drawAbout(const State& s) {
    drawText(s.aboutText, kAboutText, m_paraFormat.get(), kText);
    for (size_t i = 0; i < s.about.size(); ++i) {
        const float y = kARow0 + i * kARowPitch;
        drawText(s.about[i].label, {60, y, 360, y + kARowPitch}, m_noteFormat.get(), kTextDim);
        drawText(s.about[i].value, {360, y, 1540, y + kARowPitch}, m_noteFormat.get(), kText);
    }
    if (!s.removable) return;
    drawText(L"Plugins are programs that run on this PC while they're switched on. Install only plugins you trust.", kAboutNote,
             m_paraFormat.get(), kTextDim);
    if (s.removeConfirm) {
        drawText(L"Remove “" + s.pluginName + L"”?", kRemoveText, m_headFormat.get(), kWarn);
        drawButton(kRemoveYes, WidgetsControl::Confirm, nullptr, L"Remove", true, s);
        drawButton(kRemoveNo, WidgetsControl::Cancel, nullptr, L"Cancel", false, s);
    } else {
        drawButton(kRemoveRect, WidgetsControl::Remove, L"", L"Remove", false, s);  // Delete
        drawText(s.message, {430, 880, 1540, 970}, m_paraFormat.get(), s.messageError ? kError : kGood);
    }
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

void WidgetsPanel::drawImport(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    drawButton(kHeaderButton, WidgetsControl::Rescan, L"", L"Rescan", false, s);  // Refresh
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
             L"it starts switched off. Rescan reads the installed plugins again.\n"
             L"A plugin is a program that runs with your rights: install only plugins you trust.",
             kImportNote, m_paraFormat.get(), kTextDim);
    drawText(s.message, kImportMessage, m_paraFormat.get(), s.messageError ? kError : kGood);
}

void WidgetsPanel::draw(const State& s) {
    prepareThumbnails(s);
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();
    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);
    {
        const bool hover = s.hover.control == WidgetsControl::Close;
        const bool pressed = s.pressed.control == WidgetsControl::Close;
        brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.55f} : D2D1_COLOR_F{1, 1, 1, hover ? 0.16f : 0.08f});
        d2d->FillRoundedRectangle({kCloseRect, 24, 24}, brush);
        drawText(L"", kCloseRect, m_closeIconFormat.get(), hover ? kText : kTextDim);  // Cancel
    }
    if (s.view == WidgetsView::Plugin) {
        drawPluginHeader(s);
        switch (s.tab) {
            case WidgetsTab::Widgets: drawWidgets(s); break;
            case WidgetsTab::Look: drawLook(s); break;
            case WidgetsTab::Presets: drawPresets(s); break;
            case WidgetsTab::Settings: drawSettings(s); break;
            case WidgetsTab::Shortcuts: drawShortcuts(s); break;
            case WidgetsTab::About: drawAbout(s); break;
        }
        return;
    }
    if (s.view != WidgetsView::Plugins) {
        drawButton(kBackRect, WidgetsControl::Back, L"", L"Back", false, s);  // Back
        const std::wstring title = s.view == WidgetsView::Widget ? s.widgetName
                                   : s.view == WidgetsView::Import ? std::wstring(L"Import a plugin")
                                                                   : s.pluginName;
        drawText(title, kTitleRect, m_headFormat.get(), kText);
    }
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({40, 128, kWidth - 40.0f, 131}, brush);
    switch (s.view) {
        case WidgetsView::Plugins: drawPlugins(s); break;
        case WidgetsView::Widget: drawWidget(s); break;
        case WidgetsView::NewPreset: drawNewPreset(s); break;
        case WidgetsView::Import: drawImport(s); break;
        case WidgetsView::Plugin: break;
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
