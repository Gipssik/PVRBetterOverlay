#include "windowbar.h"

#include <cwchar>

namespace pd {

namespace {
constexpr D2D1_RECT_F kGrabRect{8, 8, 688, 102};
constexpr D2D1_RECT_F kGrabRectShort{8, 8, 588, 102};  // with Restore beside it
constexpr D2D1_RECT_F kRestoreRect{602, 8, 692, 102};
constexpr D2D1_RECT_F kPinRect{702, 8, 792, 102};
constexpr D2D1_RECT_F kSettingsRect{802, 8, 892, 102};
constexpr D2D1_RECT_F kRemoveRect{902, 8, 992, 102};

// Segoe Fluent Icons.
constexpr const wchar_t* kIconGrip = L"";      // GripperBarHorizontal
constexpr const wchar_t* kIconPin = L"";       // Pin
constexpr const wchar_t* kIconPinned = L"";    // PinnedFill
constexpr const wchar_t* kIconSettings = L"";  // Settings
constexpr const wchar_t* kIconRemove = L"";    // Cancel
constexpr const wchar_t* kIconRestore = L"\uE923";  // ChromeRestore

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.90f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.10f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.70f, 0.73f, 0.80f, 1};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kDanger{1.0f, 0.45f, 0.42f, 1};

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

D2D1_RECT_F rectOf(BarElement e, bool minimized) {
    switch (e) {
        case BarElement::Grab: return minimized ? kGrabRectShort : kGrabRect;
        case BarElement::Restore: return minimized ? kRestoreRect : D2D1_RECT_F{};
        case BarElement::Pin: return kPinRect;
        case BarElement::Settings: return kSettingsRect;
        case BarElement::Remove: return kRemoveRect;
        default: return {};
    }
}
}  // namespace

bool WindowBar::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_titleFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_titleFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_titleFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    winrt::com_ptr<IDWriteInlineObject> ellipsis;
    m_surface.dwrite()->CreateEllipsisTrimmingSign(m_titleFormat.get(), ellipsis.put());
    m_titleFormat->SetTrimming(&trimming, ellipsis.get());
    m_iconFormat = m_surface.makeIconFormat(44);
    m_iconFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_gripFormat = m_surface.makeIconFormat(40);
    m_gripFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return true;
}

void WindowBar::shutdown() { m_surface.shutdown(); }

BarElement WindowBar::hitTest(float u, float v, bool minimized) {
    const float x = u * kWidth, y = v * kHeight;
    for (const BarElement e : {BarElement::Grab, BarElement::Restore, BarElement::Pin, BarElement::Settings, BarElement::Remove}) {
        const D2D1_RECT_F r = rectOf(e, minimized);
        if (r.right > r.left && inside(r, x, y)) return e;
    }
    return BarElement::None;
}

void WindowBar::drawButton(BarElement e, const State& s, const wchar_t* icon, bool on, bool danger) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const D2D1_RECT_F r = rectOf(e, s.minimized);
    const bool hover = s.hover == e, pressed = s.pressed == e;
    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.0f};
    if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.42f : 0.30f};
    if (hover && danger) fill = {kDanger.r, kDanger.g, kDanger.b, 0.30f};
    if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.60f};
    if (fill.a > 0) {
        brush->SetColor(fill);
        d2d->FillRoundedRectangle({r, 24, 24}, brush);
    }
    brush->SetColor(on ? D2D1_COLOR_F{0.78f, 0.88f, 1.0f, 1} : hover && danger ? kDanger : kText);
    d2d->DrawText(icon, static_cast<UINT32>(wcslen(icon)), m_iconFormat.get(), r, brush);
}

void WindowBar::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();
    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 55, 55}, brush);
    brush->SetColor(s.grabbed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.9f} : kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 53.5f, 53.5f}, brush, s.grabbed ? 4.0f : 3.0f);

    const D2D1_RECT_F grab = rectOf(BarElement::Grab, s.minimized);
    const bool grabHot = s.hover == BarElement::Grab || s.pressed == BarElement::Grab || s.grabbed;
    if (grabHot) {
        brush->SetColor(s.grabbed || s.pressed == BarElement::Grab ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.35f}
                                                                    : D2D1_COLOR_F{1, 1, 1, 0.10f});
        d2d->FillRoundedRectangle({grab, 47, 47}, brush);
    }
    brush->SetColor(grabHot ? kText : kTextDim);
    d2d->DrawText(kIconGrip, 1, m_gripFormat.get(), {grab.left + 18, grab.top, grab.left + 88, grab.bottom}, brush);
    brush->SetColor(kText);
    d2d->DrawText(s.title.c_str(), static_cast<UINT32>(s.title.size()), m_titleFormat.get(),
                  {grab.left + 100, grab.top, grab.right - 20, grab.bottom}, brush);

    if (s.minimized) drawButton(BarElement::Restore, s, kIconRestore, false, false);

    drawButton(BarElement::Pin, s, s.pinned ? kIconPinned : kIconPin, s.pinned, false);
    drawButton(BarElement::Settings, s, kIconSettings, false, false);
    drawButton(BarElement::Remove, s, kIconRemove, false, true);
}

bool WindowBar::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* WindowBar::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
