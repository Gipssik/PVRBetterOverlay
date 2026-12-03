#include "settingspanel.h"

#include <algorithm>
#include <cwchar>
#include <utility>
#include <vector>

namespace pd {

namespace {
// Layout in canvas pixels.
constexpr D2D1_RECT_F kTabDisplay{40, 28, 290, 108};
constexpr D2D1_RECT_F kTabHeadset{302, 28, 552, 108};
constexpr D2D1_RECT_F kTabAudio{564, 28, 814, 108};
constexpr D2D1_RECT_F kTabUpdates{826, 28, 1076, 108};
constexpr D2D1_RECT_F kTabTips{1088, 28, 1338, 108};
constexpr D2D1_RECT_F kCloseRect{1430, 28, 1560, 108};
constexpr float kLabelLeft = 60, kTrackLeft = 470, kTrackRight = 1310, kValueRight = 1540;
constexpr float kRowH = 110;
constexpr float kRow[] = {190, 310, 430, 550, 670};
constexpr float kToggleW = 120, kToggleH = 64;

// Display tab buttons.
constexpr D2D1_RECT_F kCurvedRect{470, 400, 730, 460};
constexpr D2D1_RECT_F kFlatRect{745, 400, 1005, 460};
constexpr D2D1_RECT_F kRecenterRect{60, 760, 480, 900};
constexpr D2D1_RECT_F kRoomSetupRect{500, 760, 920, 900};

// Headset tab rows.
constexpr float kHsVolume = 190, kHsBrightness = 340, kHsQuality = 460, kHsSmoothing = 620, kHsFoveated = 740;
constexpr D2D1_RECT_F kMuteRect{330, kHsVolume - 40, 420, kHsVolume + 40};

// Audio tab.
constexpr float kListLeft[2] = {50, 815}, kListW = 735, kListTop = 190, kItemH = 76;
constexpr int kMaxItems = 7;
constexpr D2D1_RECT_F kRestoreRect{50, 840, 560, 950};

// Updates tab.
constexpr D2D1_RECT_F kVersionRect{60, 150, 1540, 215};
constexpr D2D1_RECT_F kUpdateLineRect{60, 220, 1540, 290};
constexpr float kProgressY = 318;
constexpr D2D1_RECT_F kUpdateNoteRect{60, 295, 1540, 345};
constexpr float kNotesTop = 365, kNotesLineH = 44;
constexpr int kMaxNoteLines = 7;
constexpr float kUpdateButtonsTop = 745, kUpdateButtonsBottom = 840, kUpdateButtonW = 440, kUpdateButtonGap = 20;
constexpr float kUpdateAutoRow = 910;

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.92f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kHighlight{0.55f, 0.76f, 1.0f, 1};
const D2D1_COLOR_F kError{1.0f, 0.55f, 0.50f, 1};

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

D2D1_RECT_F rowRect(float y) { return {kLabelLeft - 20, y - kRowH / 2, kValueRight + 20, y + kRowH / 2}; }
D2D1_RECT_F toggleRect(float y) { return {kTrackLeft, y - kToggleH / 2, kTrackLeft + kToggleW, y + kToggleH / 2}; }
// The Updates tab's buttons, left to right, for the current state.
std::vector<std::pair<SettingsControl, D2D1_RECT_F>> updateButtons(const SettingsPanel::State& s) {
    std::vector<SettingsControl> controls;
    if (s.updateAvailable) {
        controls.push_back(s.updateCanInstall ? SettingsControl::UpdateInstall : SettingsControl::UpdateOpenPage);
        if (!s.updateSkipped) controls.push_back(SettingsControl::UpdateSkip);
    }
    controls.push_back(SettingsControl::UpdateCheck);
    std::vector<std::pair<SettingsControl, D2D1_RECT_F>> out;
    float x = kLabelLeft;
    for (const auto c : controls) {
        out.push_back({c, {x, kUpdateButtonsTop, x + kUpdateButtonW, kUpdateButtonsBottom}});
        x += kUpdateButtonW + kUpdateButtonGap;
    }
    return out;
}

D2D1_RECT_F itemRect(int column, int i) {
    const float top = kListTop + 70 + i * kItemH;
    return {kListLeft[column], top, kListLeft[column] + kListW, top + kItemH - 8};
}
}  // namespace

bool SettingsPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_tabFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_labelFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_valueFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_buttonFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_noteFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_iconFormat = m_surface.makeIconFormat(40);
    m_listFormat = m_surface.makeTextFormat(32, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_titleFormat = m_surface.makeTextFormat(34, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_headFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    m_paraFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    winrt::com_ptr<IDWriteInlineObject> ellipsis;
    m_surface.dwrite()->CreateEllipsisTrimmingSign(m_listFormat.get(), ellipsis.put());
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    m_listFormat->SetTrimming(&trimming, ellipsis.get());
    return true;
}

void SettingsPanel::shutdown() { m_surface.shutdown(); }

float SettingsPanel::sliderValueAt(float u) const {
    return std::clamp((u * kWidth - kTrackLeft) / (kTrackRight - kTrackLeft), 0.0f, 1.0f);
}

SettingsHit SettingsPanel::hitTest(float u, float v, const State& s) const {
    const float x = u * kWidth, y = v * kHeight;
    if (inside(kTabDisplay, x, y)) return {SettingsControl::TabDisplay};
    if (inside(kTabHeadset, x, y)) return {SettingsControl::TabHeadset};
    if (inside(kTabAudio, x, y)) return {SettingsControl::TabAudio};
    if (inside(kTabUpdates, x, y)) return {SettingsControl::TabUpdates};
    if (inside(kTabTips, x, y)) return {SettingsControl::TabTips};
    if (inside(kCloseRect, x, y)) return {SettingsControl::Close};
    auto slider = [&](float row) {
        const D2D1_RECT_F r{kTrackLeft - 40, row - kRowH / 2, kTrackRight + 40, row + kRowH / 2};
        return inside(r, x, y);
    };
    switch (s.tab) {
        case SettingsTab::Display:
            if (slider(kRow[0])) return {SettingsControl::SizeSlider};
            if (slider(kRow[1])) return {SettingsControl::DistanceSlider};
            if (inside(kCurvedRect, x, y)) return {SettingsControl::Curved};
            if (inside(kFlatRect, x, y)) return {SettingsControl::Flat};
            if (inside(rowRect(kRow[3]), x, y)) return {SettingsControl::Environment};
            if (inside(kRecenterRect, x, y)) return {SettingsControl::Recenter};
            if (inside(kRoomSetupRect, x, y)) return {SettingsControl::RoomSetup};
            break;
        case SettingsTab::Headset:
            if (s.volumeValid) {
                if (inside(kMuteRect, x, y)) return {SettingsControl::HeadsetMute};
                if (slider(kHsVolume)) return {SettingsControl::HeadsetVolume};
            }
            if (!s.headsetValid) break;
            if (slider(kHsBrightness)) return {SettingsControl::Brightness};
            if (slider(kHsQuality)) return {SettingsControl::Quality};
            if (inside(rowRect(kHsSmoothing), x, y)) return {SettingsControl::SmartSmoothing};
            if (inside(rowRect(kHsFoveated), x, y)) return {SettingsControl::Foveated};
            break;
        case SettingsTab::Audio:
            for (int i = 0; i < std::min<int>(kMaxItems, static_cast<int>(s.outputs.size())); ++i) {
                if (inside(itemRect(0, i), x, y)) return {SettingsControl::AudioOutput, i};
            }
            for (int i = 0; i < std::min<int>(kMaxItems, static_cast<int>(s.inputs.size())); ++i) {
                if (inside(itemRect(1, i), x, y)) return {SettingsControl::AudioInput, i};
            }
            if (s.canRestore && inside(kRestoreRect, x, y)) return {SettingsControl::AudioRestore};
            break;
        case SettingsTab::Updates:
            if (!s.updateBusy) {
                for (const auto& [control, r] : updateButtons(s)) {
                    if (inside(r, x, y)) return {control};
                }
            }
            if (inside(rowRect(kUpdateAutoRow), x, y)) return {SettingsControl::UpdateAuto};
            break;
        case SettingsTab::Tips: break;
    }
    return {};
}

void SettingsPanel::drawTab(SettingsControl control, const wchar_t* label, bool active, const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const D2D1_RECT_F r = control == SettingsControl::TabDisplay   ? kTabDisplay
                          : control == SettingsControl::TabHeadset ? kTabHeadset
                          : control == SettingsControl::TabAudio   ? kTabAudio
                          : control == SettingsControl::TabUpdates ? kTabUpdates
                          : control == SettingsControl::TabTips    ? kTabTips
                                                                   : kCloseRect;
    const bool hover = s.hover.control == control;
    if (active || hover) {
        brush->SetColor(active ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.28f} : D2D1_COLOR_F{1, 1, 1, 0.10f});
        d2d->FillRoundedRectangle({r, 24, 24}, brush);
    }
    brush->SetColor(active ? kText : kTextDim);
    d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_tabFormat.get(), r, brush);
}

void SettingsPanel::drawSlider(float y, SettingsControl control, const wchar_t* label, float value,
                               const std::wstring& text, const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    brush->SetColor(kText);
    d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_labelFormat.get(), {kLabelLeft, y - 40, kTrackLeft - 20, y + 40},
                  brush);
    const float knobX = kTrackLeft + std::clamp(value, 0.0f, 1.0f) * (kTrackRight - kTrackLeft);
    brush->SetColor({1, 1, 1, 0.16f});
    d2d->FillRoundedRectangle({{kTrackLeft, y - 6, kTrackRight, y + 6}, 6, 6}, brush);
    brush->SetColor(kAccent);
    d2d->FillRoundedRectangle({{kTrackLeft, y - 6, knobX, y + 6}, 6, 6}, brush);
    const bool active = s.hover.control == control || s.pressed.control == control;
    brush->SetColor(D2D1_COLOR_F{1, 1, 1, 1});
    d2d->FillEllipse({{knobX, y}, active ? 26.0f : 21.0f, active ? 26.0f : 21.0f}, brush);
    brush->SetColor(kText);
    d2d->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_valueFormat.get(),
                  {kTrackRight + 20, y - 40, kValueRight, y + 40}, brush);
}

void SettingsPanel::drawToggle(float y, SettingsControl control, const wchar_t* label, bool on, const State& s,
                               const wchar_t* note) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const bool hover = s.hover.control == control;
    if (hover) {
        brush->SetColor({1, 1, 1, 0.06f});
        d2d->FillRoundedRectangle({rowRect(y), 22, 22}, brush);
    }
    brush->SetColor(kText);
    d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_labelFormat.get(),
                  {kLabelLeft, y - 40, kTrackLeft - 20, y + 40}, brush);
    // Switch: pill with a knob.
    const D2D1_RECT_F r = toggleRect(y);
    brush->SetColor(on ? kAccent : D2D1_COLOR_F{1, 1, 1, 0.20f});
    d2d->FillRoundedRectangle({r, kToggleH / 2, kToggleH / 2}, brush);
    brush->SetColor(D2D1_COLOR_F{1, 1, 1, 1});
    const float kx = on ? r.right - kToggleH / 2 : r.left + kToggleH / 2;
    d2d->FillEllipse({{kx, y}, kToggleH / 2 - 7, kToggleH / 2 - 7}, brush);
    if (note) {
        brush->SetColor(kTextDim);
        d2d->DrawText(note, static_cast<UINT32>(wcslen(note)), m_noteFormat.get(), {r.right + 40, y - 40, kValueRight, y + 40},
                      brush);
    }
}

void SettingsPanel::drawButton(const D2D1_RECT_F& r, SettingsControl control, const wchar_t* icon,
                               const wchar_t* label, bool on, const State& s, int index) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const bool hover = s.hover.control == control && s.hover.index == index;
    const bool pressed = s.pressed.control == control && s.pressed.index == index;
    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.08f};
    if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.38f : 0.28f};
    if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.55f};
    brush->SetColor(fill);
    d2d->FillRoundedRectangle({r, 22, 22}, brush);
    brush->SetColor(kText);
    if (icon) {
        // Icon left of the label, centered together.
        winrt::com_ptr<IDWriteTextLayout> layout;
        m_surface.dwrite()->CreateTextLayout(label, static_cast<UINT32>(wcslen(label)), m_buttonFormat.get(), 2000, 100,
                                             layout.put());
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        const float iconW = 44, gap = 16, total = iconW + gap + m.width;
        const float left = (r.left + r.right - total) / 2;
        d2d->DrawText(icon, static_cast<UINT32>(wcslen(icon)), m_iconFormat.get(), {left, r.top, left + iconW, r.bottom}, brush);
        d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_buttonFormat.get(),
                      {left + iconW + gap - 1000 + m.width / 2, r.top, left + iconW + gap + 1000 + m.width / 2, r.bottom},
                      brush);
    } else {
        d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_buttonFormat.get(), r, brush);
    }
}

void SettingsPanel::drawDeviceList(float x, const wchar_t* title, const std::vector<std::wstring>& names,
                                   int selected, SettingsControl control, const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const int column = control == SettingsControl::AudioOutput ? 0 : 1;
    brush->SetColor(kText);
    d2d->DrawText(title, static_cast<UINT32>(wcslen(title)), m_titleFormat.get(), {x + 10, kListTop, x + kListW, kListTop + 60},
                  brush);
    const int count = std::min<int>(kMaxItems, static_cast<int>(names.size()));
    for (int i = 0; i < count; ++i) {
        const D2D1_RECT_F r = itemRect(column, i);
        const bool isDefault = i == selected;
        const bool hover = s.hover.control == control && s.hover.index == i;
        const bool pressed = s.pressed.control == control && s.pressed.index == i;
        if (isDefault || hover || pressed) {
            D2D1_COLOR_F fill = isDefault ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.26f} : D2D1_COLOR_F{1, 1, 1, 0.08f};
            if (hover && isDefault) fill.a = 0.34f;
            if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.5f};
            brush->SetColor(fill);
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        if (isDefault) {
            brush->SetColor(D2D1_COLOR_F{0.75f, 0.86f, 1.0f, 1});
            d2d->DrawText(L"", 1, m_iconFormat.get(), {r.left + 8, r.top, r.left + 68, r.bottom}, brush);  // checkmark
        }
        brush->SetColor(isDefault ? kText : kTextDim);
        d2d->DrawText(names[i].c_str(), static_cast<UINT32>(names[i].size()), m_listFormat.get(),
                      {r.left + 76, r.top, r.right - 16, r.bottom}, brush);
    }
    if (static_cast<int>(names.size()) > kMaxItems) {
        wchar_t more[32];
        swprintf(more, 32, L"+%d more", static_cast<int>(names.size()) - kMaxItems);
        brush->SetColor(kTextDim);
        const D2D1_RECT_F last = itemRect(column, kMaxItems);
        d2d->DrawText(more, static_cast<UINT32>(wcslen(more)), m_noteFormat.get(), {last.left + 76, last.top, last.right, last.top + 40},
                      brush);
    }
}

void SettingsPanel::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();

    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);

    drawTab(SettingsControl::TabDisplay, L"Display", s.tab == SettingsTab::Display, s);
    drawTab(SettingsControl::TabHeadset, L"Headset", s.tab == SettingsTab::Headset, s);
    drawTab(SettingsControl::TabAudio, L"Audio", s.tab == SettingsTab::Audio, s);
    drawTab(SettingsControl::TabUpdates, L"Updates", s.tab == SettingsTab::Updates, s);
    drawTab(SettingsControl::TabTips, L"Tips", s.tab == SettingsTab::Tips, s);
    drawTab(SettingsControl::Close, L"Close", false, s);
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({40, 128, kWidth - 40.0f, 131}, brush);

    switch (s.tab) {
        case SettingsTab::Display: {
            drawSlider(kRow[0], SettingsControl::SizeSlider, s.theater ? L"Size (theater)" : L"Size", s.size, s.sizeText, s);
            drawSlider(kRow[1], SettingsControl::DistanceSlider, s.theater ? L"Distance (theater)" : L"Distance", s.distance,
                       s.distanceText, s);
            brush->SetColor(kText);
            d2d->DrawText(L"Layout", 6, m_labelFormat.get(), {kLabelLeft, kRow[2] - 40, kTrackLeft - 20, kRow[2] + 40}, brush);
            drawButton(kCurvedRect, SettingsControl::Curved, nullptr, L"Curved", s.curved, s);
            drawButton(kFlatRect, SettingsControl::Flat, nullptr, L"Flat", !s.curved, s);
            drawToggle(kRow[3], SettingsControl::Environment, L"Environment", s.environment, s, L"Clouds when no game runs");
            drawButton(kRecenterRect, SettingsControl::Recenter, L"", L"Recenter", false, s);
            drawButton(kRoomSetupRect, SettingsControl::RoomSetup, L"", L"Room setup", false, s);
            break;
        }
        case SettingsTab::Headset: {
            if (s.volumeValid) {
                drawSlider(kHsVolume, SettingsControl::HeadsetVolume, L"Volume", s.muted ? 0.0f : s.volume,
                           s.muted ? std::wstring(L"Muted") : s.volumeText, s);
                // Speaker / muted speaker button between the label and the track.
                const bool hover = s.hover.control == SettingsControl::HeadsetMute;
                const bool pressed = s.pressed.control == SettingsControl::HeadsetMute;
                D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.08f};
                if (s.muted) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.38f : 0.28f};
                if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.55f};
                brush->SetColor(fill);
                d2d->FillRoundedRectangle({kMuteRect, 20, 20}, brush);
                brush->SetColor(kText);
                d2d->DrawText(s.muted ? L"\uE74F" : L"\uE767", 1, m_iconFormat.get(), kMuteRect, brush);  // Mute / Volume
                brush->SetColor(kTextDim);
                d2d->DrawText(s.volumeNote.c_str(), static_cast<UINT32>(s.volumeNote.size()), m_noteFormat.get(),
                              {kTrackLeft, kHsVolume + 34, kValueRight, kHsVolume + 74}, brush);
            }
            if (!s.headsetValid) {
                brush->SetColor(kTextDim);
                const wchar_t* msg = L"Pimax service not available. Is Pimax Play running?";
                d2d->DrawText(msg, static_cast<UINT32>(wcslen(msg)), m_labelFormat.get(),
                              {kLabelLeft, kHsBrightness - 40, kWidth - 60.0f, kHsBrightness + 60}, brush);
                break;
            }
            drawSlider(kHsBrightness, SettingsControl::Brightness, L"Brightness", s.brightness, s.brightnessText, s);
            drawSlider(kHsQuality, SettingsControl::Quality, L"Render quality", s.quality, s.qualityText, s);
            brush->SetColor(kTextDim);
            const wchar_t* note = L"Render quality applies to games started afterwards.";
            d2d->DrawText(note, static_cast<UINT32>(wcslen(note)), m_noteFormat.get(),
                          {kTrackLeft, kHsQuality + 34, kValueRight, kHsQuality + 74}, brush);
            drawToggle(kHsSmoothing, SettingsControl::SmartSmoothing, L"Smart Smoothing", s.smartSmoothing, s);
            drawToggle(kHsFoveated, SettingsControl::Foveated, L"Foveated rendering", s.foveated, s);
            brush->SetColor(kTextDim);
            const wchar_t* scope = L"Brightness and below: Pimax Play's global defaults; per-game profiles can override them.";
            d2d->DrawText(scope, static_cast<UINT32>(wcslen(scope)), m_noteFormat.get(), {kLabelLeft, 880, kValueRight, 930},
                          brush);
            break;
        }
        case SettingsTab::Audio: {
            drawDeviceList(kListLeft[0], L"Output", s.outputs, s.defaultOutput, SettingsControl::AudioOutput, s);
            drawDeviceList(kListLeft[1], L"Input", s.inputs, s.defaultInput, SettingsControl::AudioInput, s);
            if (s.canRestore) {
                drawButton(kRestoreRect, SettingsControl::AudioRestore, L"", L"Restore previous", false, s);
                brush->SetColor(kTextDim);
                d2d->DrawText(s.restoreText.c_str(), static_cast<UINT32>(s.restoreText.size()), m_noteFormat.get(),
                              {kRestoreRect.right + 30, kRestoreRect.top, kValueRight, kRestoreRect.bottom}, brush);
            } else {
                brush->SetColor(kTextDim);
                const wchar_t* hint = L"Sets the Windows default and communications device.";
                d2d->DrawText(hint, static_cast<UINT32>(wcslen(hint)), m_noteFormat.get(),
                              {kRestoreRect.left, kRestoreRect.top, kValueRight, kRestoreRect.bottom}, brush);
            }
            break;
        }
        case SettingsTab::Updates: drawUpdates(s); break;
        case SettingsTab::Tips: drawTips(); break;
    }
}

void SettingsPanel::drawUpdates(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const std::wstring title = L"PVRBetterOverlay " + s.version;
    brush->SetColor(kText);
    d2d->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_headFormat.get(), kVersionRect, brush);
    brush->SetColor(s.updateTone == 1 ? kHighlight : s.updateTone == 2 ? kError : kTextDim);
    d2d->DrawText(s.updateLine.c_str(), static_cast<UINT32>(s.updateLine.size()), m_labelFormat.get(), kUpdateLineRect, brush);

    if (s.updateProgress >= 0) {
        const float left = kLabelLeft, right = kValueRight;
        brush->SetColor({1, 1, 1, 0.16f});
        d2d->FillRoundedRectangle({{left, kProgressY - 7, right, kProgressY + 7}, 7, 7}, brush);
        brush->SetColor(kAccent);
        const float fill = left + (right - left) * std::clamp(s.updateProgress, 0, 100) / 100.0f;
        d2d->FillRoundedRectangle({{left, kProgressY - 7, std::max(fill, left + 14), kProgressY + 7}, 7, 7}, brush);
    } else if (!s.updateNote.empty()) {
        brush->SetColor(kTextDim);
        d2d->DrawText(s.updateNote.c_str(), static_cast<UINT32>(s.updateNote.size()), m_noteFormat.get(), kUpdateNoteRect,
                      brush);
    }

    if (!s.updateNotes.empty()) {
        brush->SetColor(kText);
        d2d->DrawText(s.notesTitle.c_str(), static_cast<UINT32>(s.notesTitle.size()), m_titleFormat.get(),
                      {kLabelLeft, kNotesTop, kValueRight, kNotesTop + 56}, brush);
        brush->SetColor(kTextDim);
        const int count = std::min<int>(kMaxNoteLines, static_cast<int>(s.updateNotes.size()));
        for (int i = 0; i < count; ++i) {
            const float top = kNotesTop + 60 + i * kNotesLineH;
            const auto& line = s.updateNotes[i];
            d2d->DrawText(line.c_str(), static_cast<UINT32>(line.size()), m_listFormat.get(),
                          {kLabelLeft + 10, top, kValueRight, top + kNotesLineH}, brush);
        }
    }

    for (const auto& [control, r] : updateButtons(s)) {
        const wchar_t* label = control == SettingsControl::UpdateInstall    ? L"Update now"
                               : control == SettingsControl::UpdateOpenPage ? L"Open download page"
                               : control == SettingsControl::UpdateSkip     ? L"Skip this version"
                               : s.updateAvailable                          ? L"Check again"
                                                                            : L"Check now";
        const bool primary = control == SettingsControl::UpdateInstall || control == SettingsControl::UpdateOpenPage;
        if (s.updateBusy) {
            brush->SetColor({1, 1, 1, 0.04f});
            d2d->FillRoundedRectangle({r, 22, 22}, brush);
            brush->SetColor({kTextDim.r, kTextDim.g, kTextDim.b, 0.5f});
            d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_buttonFormat.get(), r, brush);
        } else {
            drawButton(r, control, nullptr, label, primary, s);
        }
    }
    drawToggle(kUpdateAutoRow, SettingsControl::UpdateAuto, L"Check automatically", s.updateAuto, s,
               L"Looks for new releases on GitHub");
}

void SettingsPanel::drawTips() {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    struct Section {
        const wchar_t* title;
        std::vector<const wchar_t*> lines;
    };
    const Section left[] = {
        {L"Keyboard",
         {L"Pull the trigger on a key to press it; keep holding to hold it (letters and arrows repeat).",
          L"One capital: pull the trigger on Shift, move to the letter, let go. Works with Ctrl / Alt too.",
          L"Click the stick on a key to latch it down; click it again to let go. Latch Ctrl and Shift, "
          L"then press Esc for Ctrl+Shift+Esc.",
          L"The globe key switches to the next input language (like Win+Space).",
          L"Latched keys let go when the keyboard closes or the overlay hides."}},
    };
    const Section right[] = {
        {L"Controllers",
         {L"Point + trigger: click and drag. B / Y: right click. Stick: scroll.",
          L"Grip + stick up / down: resize all screens. Grip + stick left / right: closer / farther.",
          L"Moving the physical mouse takes the cursor; turning the controller or clicking takes it back.",
          L"While an administrator window is in front, Windows keeps the cursor and keys from the overlay. "
          L"Click another window with the mouse."}},
        {L"Home button", {L"Press: show / hide the overlay. Hold: recenter the screens in front of you."}},
    };
    auto column = [&](const Section* sections, size_t count, float x0, float x1) {
        float y = 160;
        for (size_t i = 0; i < count; ++i) {
            brush->SetColor(kHighlight);
            const auto* title = sections[i].title;
            d2d->DrawText(title, static_cast<UINT32>(wcslen(title)), m_headFormat.get(), {x0, y, x1, y + 56}, brush);
            y += 66;
            for (const wchar_t* line : sections[i].lines) {
                winrt::com_ptr<IDWriteTextLayout> layout;
                m_surface.dwrite()->CreateTextLayout(line, static_cast<UINT32>(wcslen(line)), m_paraFormat.get(),
                                                     x1 - x0 - 34, 600, layout.put());
                DWRITE_TEXT_METRICS m{};
                layout->GetMetrics(&m);
                brush->SetColor(kAccent);
                d2d->FillEllipse({{x0 + 9, y + 21}, 6, 6}, brush);
                brush->SetColor(kText);
                d2d->DrawTextLayout({x0 + 34, y}, layout.get(), brush);
                y += m.height + 22;
            }
            y += 26;
        }
    };
    column(left, std::size(left), 60, 760);
    column(right, std::size(right), 840, 1540);
}

bool SettingsPanel::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* SettingsPanel::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
