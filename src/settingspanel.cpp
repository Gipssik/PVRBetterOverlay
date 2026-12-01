#include "settingspanel.h"

#include <algorithm>
#include <cwchar>

namespace pd {

namespace {
// Layout in canvas pixels.
constexpr D2D1_RECT_F kTabDisplay{40, 28, 300, 108};
constexpr D2D1_RECT_F kTabHeadset{315, 28, 575, 108};
constexpr D2D1_RECT_F kTabAudio{590, 28, 850, 108};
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

// Audio tab.
constexpr float kListLeft[2] = {50, 815}, kListW = 735, kListTop = 190, kItemH = 76;
constexpr int kMaxItems = 7;
constexpr D2D1_RECT_F kRestoreRect{50, 840, 560, 950};

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.92f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

D2D1_RECT_F rowRect(float y) { return {kLabelLeft - 20, y - kRowH / 2, kValueRight + 20, y + kRowH / 2}; }
D2D1_RECT_F toggleRect(float y) { return {kTrackLeft, y - kToggleH / 2, kTrackLeft + kToggleW, y + kToggleH / 2}; }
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
            if (!s.headsetValid) break;
            if (slider(kRow[0])) return {SettingsControl::Brightness};
            if (slider(kRow[1])) return {SettingsControl::Quality};
            if (inside(rowRect(kRow[2] + 40), x, y)) return {SettingsControl::SmartSmoothing};
            if (inside(rowRect(kRow[3] + 40), x, y)) return {SettingsControl::Foveated};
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
    }
    return {};
}

void SettingsPanel::drawTab(SettingsControl control, const wchar_t* label, bool active, const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const D2D1_RECT_F r = control == SettingsControl::TabDisplay   ? kTabDisplay
                          : control == SettingsControl::TabHeadset ? kTabHeadset
                          : control == SettingsControl::TabAudio   ? kTabAudio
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
            if (!s.headsetValid) {
                brush->SetColor(kTextDim);
                const wchar_t* msg = L"Pimax service not available. Is Pimax Play running?";
                d2d->DrawText(msg, static_cast<UINT32>(wcslen(msg)), m_labelFormat.get(), {kLabelLeft, 300, kWidth - 60.0f, 400},
                              brush);
                break;
            }
            drawSlider(kRow[0], SettingsControl::Brightness, L"Brightness", s.brightness, s.brightnessText, s);
            drawSlider(kRow[1], SettingsControl::Quality, L"Render quality", s.quality, s.qualityText, s);
            brush->SetColor(kTextDim);
            const wchar_t* note = L"Render quality applies to games started afterwards.";
            d2d->DrawText(note, static_cast<UINT32>(wcslen(note)), m_noteFormat.get(),
                          {kTrackLeft, kRow[1] + 34, kValueRight, kRow[1] + 74}, brush);
            drawToggle(kRow[2] + 40, SettingsControl::SmartSmoothing, L"Smart Smoothing", s.smartSmoothing, s);
            drawToggle(kRow[3] + 40, SettingsControl::Foveated, L"Foveated rendering", s.foveated, s);
            brush->SetColor(kTextDim);
            const wchar_t* scope = L"Pimax Play's global defaults; per-game profiles can override them.";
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
    }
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
