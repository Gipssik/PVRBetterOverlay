#include "panel.h"

#include <algorithm>
#include <cwchar>

#include "log.h"

namespace pd {

namespace {
// Layout in canvas pixels: ten 170x170 buttons in three groups, status on the right.
constexpr float kTop = 25, kBottom = 195, kButtonW = 170;
constexpr float kGamesX = 30, kTheaterX = 215, kPassthroughX = 400, kKeyboardX = 585;
constexpr float kScreenshotX = 790, kRecordX = 975;
constexpr float kCalibrateX = 1180, kWindowsX = 1365, kWidgetsX = 1550, kSettingsX = 1735;
constexpr float kSeparators[] = {(kKeyboardX + kButtonW + kScreenshotX) / 2, (kRecordX + kButtonW + kCalibrateX) / 2};
constexpr D2D1_RECT_F kClockRect{1930, 40, 2270, 180};
constexpr D2D1_RECT_F kClockRectHigh{1930, 18, 2270, 132};  // with the batteries under it
constexpr float kBatteryTop = 138, kBatteryBottom = 192, kBatterySlotW = 165;

// Segoe Fluent Icons code points.
constexpr const wchar_t* kIconGames = L"";
constexpr const wchar_t* kIconTheater = L"";
constexpr const wchar_t* kIconPassthrough = L"";
constexpr const wchar_t* kIconKeyboard = L"";  // KeyboardClassic
constexpr const wchar_t* kIconScreenshot = L"";
constexpr const wchar_t* kIconCalibrate = L"";  // Location
constexpr const wchar_t* kIconWindows = L"\uE8A7";  // OpenInNewWindow
constexpr const wchar_t* kIconWidgets = L"\uEA86";  // Puzzle
constexpr const wchar_t* kIconSettings = L"";

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.88f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.70f, 0.73f, 0.80f, 1};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kRecordRed{0.93f, 0.26f, 0.26f, 1};
const D2D1_COLOR_F kGood{0.35f, 0.82f, 0.50f, 1};
const D2D1_COLOR_F kWarn{0.98f, 0.70f, 0.25f, 1};
const D2D1_COLOR_F kLow{0.96f, 0.40f, 0.38f, 1};

struct ButtonSpot {
    PanelElement element;
    float x;
};
constexpr ButtonSpot kButtons[] = {
    {PanelElement::Games, kGamesX},       {PanelElement::Theater, kTheaterX}, {PanelElement::Passthrough, kPassthroughX},
    {PanelElement::Keyboard, kKeyboardX},
    {PanelElement::Screenshot, kScreenshotX}, {PanelElement::Record, kRecordX}, {PanelElement::Calibrate, kCalibrateX},
    {PanelElement::Windows, kWindowsX},     {PanelElement::Widgets, kWidgetsX}, {PanelElement::Settings, kSettingsX},
};

D2D1_RECT_F buttonRect(PanelElement e) {
    for (const auto& b : kButtons) {
        if (b.element == e) return {b.x, kTop, b.x + kButtonW, kBottom};
    }
    return {};
}

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }
}  // namespace

bool Panel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_iconFormat = m_surface.makeIconFormat(60);
    m_labelFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_clockFormat = m_surface.makeTextFormat(72, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_batteryFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    return true;
}

void Panel::shutdown() { m_surface.shutdown(); }

PanelElement Panel::hitTest(float u, float v) const {
    const float x = u * kWidth, y = v * kHeight;
    for (const auto& b : kButtons) {
        if (inside(buttonRect(b.element), x, y)) return b.element;
    }
    return PanelElement::None;
}

void Panel::drawButton(PanelElement element, const State& s, const wchar_t* icon, const wchar_t* label, bool on) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const D2D1_RECT_F r = buttonRect(element);
    const bool hover = s.hover == element;
    const bool pressed = s.pressed == element;

    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.14f : 0.0f};
    if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.34f : 0.24f};
    if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.55f};
    if (fill.a > 0) {
        brush->SetColor(fill);
        d2d->FillRoundedRectangle({r, 28, 28}, brush);
    }
    if (icon) {
        brush->SetColor(on ? D2D1_COLOR_F{0.75f, 0.86f, 1.0f, 1} : kText);
        d2d->DrawText(icon, static_cast<UINT32>(wcslen(icon)), m_iconFormat.get(), {r.left, r.top + 18, r.right, r.top + 108},
                      brush);
    }
    brush->SetColor(on ? kText : kTextDim);
    d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_labelFormat.get(), {r.left, r.top + 112, r.right, r.bottom - 12},
                  brush);
}

void Panel::drawRecordButton(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const D2D1_RECT_F r = buttonRect(PanelElement::Record);
    const bool recording = s.record == RecordUiState::Recording;

    wchar_t label[32];
    switch (s.record) {
        case RecordUiState::Idle: wcscpy_s(label, L"Record"); break;
        case RecordUiState::Starting: wcscpy_s(label, L"Starting…"); break;
        case RecordUiState::Recording: swprintf(label, 32, L"%d:%02d", s.recordSeconds / 60, s.recordSeconds % 60); break;
        case RecordUiState::Stopping: wcscpy_s(label, L"Saving…"); break;
        case RecordUiState::Saved: wcscpy_s(label, L"Saved"); break;
        case RecordUiState::Failed: wcscpy_s(label, L"Failed"); break;
    }
    drawButton(PanelElement::Record, s, nullptr, label, false);
    if (recording) {
        brush->SetColor(D2D1_COLOR_F{kRecordRed.r, kRecordRed.g, kRecordRed.b, 0.30f});
        d2d->FillRoundedRectangle({r, 28, 28}, brush);
        brush->SetColor(kText);  // the running time should read clearly
        d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_labelFormat.get(), {r.left, r.top + 112, r.right, r.bottom - 12},
                      brush);
    }

    // Icon: red dot to start, white square to stop (drawn, so it matches the other icons' size).
    const float cx = (r.left + r.right) / 2, cy = r.top + 63;
    if (recording) {
        brush->SetColor(D2D1_COLOR_F{1, 1, 1, 1});
        d2d->FillRoundedRectangle({{cx - 22, cy - 22, cx + 22, cy + 22}, 6, 6}, brush);
    } else {
        brush->SetColor(s.record == RecordUiState::Saved ? kGood : kRecordRed);
        d2d->FillEllipse({{cx, cy}, 26, 26}, brush);
    }
}

void Panel::drawStatus(const State& s) {
    // The clock, with the controller batteries under it while Pimax Play reports them (read from its log: the
    // runtime's own battery query stalls Pimax's tracking, see system/pimaxplay.h).
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const bool batteries = s.battery[0] >= 0 || s.battery[1] >= 0;
    brush->SetColor(kText);
    const D2D1_RECT_F& at = batteries ? kClockRectHigh : kClockRect;
    const std::wstring text = s.clockSuffix.empty() ? s.clock : s.clock + L" " + s.clockSuffix;
    winrt::com_ptr<IDWriteTextLayout> layout;
    if (SUCCEEDED(m_surface.dwrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), m_clockFormat.get(),
                                                       at.right - at.left, at.bottom - at.top, layout.put()))) {
        // AM / PM smaller, so the time itself stays as big as it is with 24 hours.
        layout->SetFontSize(38, {static_cast<UINT32>(s.clock.size()), static_cast<UINT32>(text.size() - s.clock.size())});
        d2d->DrawTextLayout({at.left, at.top}, layout.get(), brush);
    }
    if (!batteries) return;
    // Right-aligned under the clock: [left] [right], each a small battery and "L 80%".
    float right = kClockRect.right;
    for (int h = 1; h >= 0; --h) {
        const int pct = s.battery[h];
        if (pct < 0) continue;
        const float left = right - kBatterySlotW;
        const float cy = (kBatteryTop + kBatteryBottom) / 2;
        const D2D1_COLOR_F tone = pct <= 15 ? kLow : pct <= 30 ? kWarn : kTextDim;
        const D2D1_RECT_F body{left, cy - 10, left + 36, cy + 10};
        brush->SetColor(tone);
        d2d->DrawRoundedRectangle({body, 4, 4}, brush, 2.5f);
        d2d->FillRectangle({body.right + 1, cy - 4.5f, body.right + 4.5f, cy + 4.5f}, brush);
        const float inner = (body.right - body.left - 7) * static_cast<float>(std::clamp(pct, 0, 100)) / 100.0f;
        if (inner > 0.5f) d2d->FillRoundedRectangle({{body.left + 3.5f, body.top + 3.5f, body.left + 3.5f + inner, body.bottom - 3.5f}, 1.5f, 1.5f}, brush);
        wchar_t label[16];
        swprintf(label, 16, L"%c %d%%", h == 0 ? L'L' : L'R', pct);
        brush->SetColor(pct <= 15 ? kLow : kTextDim);
        d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_batteryFormat.get(), {left + 48, kBatteryTop, right, kBatteryBottom},
                      brush);
        right = left - 8;
    }
}

void Panel::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();

    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);
    for (const float x : kSeparators) {
        brush->SetColor(D2D1_COLOR_F{1, 1, 1, 0.10f});
        d2d->FillRectangle({x - 1.5f, 55, x + 1.5f, kHeight - 55}, brush);
    }

    drawButton(PanelElement::Games, s, kIconGames, L"Games", s.gamesOpen);
    drawButton(PanelElement::Theater, s, kIconTheater, L"Theater", s.theaterOn);
    drawButton(PanelElement::Passthrough, s, kIconPassthrough, L"Passthrough", s.passthroughOn);
    drawButton(PanelElement::Keyboard, s, kIconKeyboard, L"Keyboard", s.keyboardOpen);

    const wchar_t* shotLabel = s.shot == ShotUiState::Busy    ? L"Capturing…"
                               : s.shot == ShotUiState::Saved  ? L"Saved"
                               : s.shot == ShotUiState::Failed ? L"Failed"
                                                               : L"Screenshot";
    drawButton(PanelElement::Screenshot, s, kIconScreenshot, shotLabel, s.shot == ShotUiState::Busy);
    drawRecordButton(s);
    drawButton(PanelElement::Calibrate, s, kIconCalibrate, L"Calibrate", false);
    drawButton(PanelElement::Windows, s, kIconWindows, L"Windows", s.windowsOpen);
    drawButton(PanelElement::Widgets, s, kIconWidgets, L"Plugins", s.widgetsOpen);
    drawButton(PanelElement::Settings, s, kIconSettings, L"Settings", s.settingsOpen);
    if (s.updateBadge) {
        // A new version is waiting in Settings > Updates.
        const D2D1_POINT_2F dot{kSettingsX + kButtonW - 40, kTop + 34};
        brush->SetColor(kBackground);
        d2d->FillEllipse({dot, 17, 17}, brush);
        brush->SetColor(kAccent);
        d2d->FillEllipse({dot, 12, 12}, brush);
    }

    drawStatus(s);
}

bool Panel::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* Panel::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
