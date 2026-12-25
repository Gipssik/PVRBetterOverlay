#include "keyboardpanel.h"

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <string>

namespace pd {

namespace {
constexpr float kGap = 10;  // between keys, in pixels
constexpr float kChoicesLeft = 1, kChoicesW = 12, kChoicesH = 0.8f;  // key units: F1 to F12

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.90f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.70f, 0.73f, 0.80f, 1};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kGood{0.35f, 0.82f, 0.50f, 1};
constexpr const wchar_t* kIconGlobe = L"";  // Segoe Fluent Icons

D2D1_RECT_F keyRect(const KeyDef& k) {
    const float u = static_cast<float>(KeyboardPanel::kUnit), m = static_cast<float>(KeyboardPanel::kMargin);
    return {m + k.x * u + kGap / 2, m + k.y * u + kGap / 2, m + (k.x + k.w) * u - kGap / 2, m + (k.y + k.h) * u - kGap / 2};
}

// What a character key types right now, in the given Windows keyboard layout.
std::wstring charLabel(const KeyDef& k, HKL layout, bool shift, bool caps) {
    BYTE state[256] = {};
    if (shift) state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
    if (caps) state[VK_CAPITAL] = 0x01;
    wchar_t buf[8] = {};
    const UINT scan = MapVirtualKeyExW(k.vk, MAPVK_VK_TO_VSC, layout);
    // Flag 0x4: don't touch the keyboard state (dead keys) of this thread.
    int n = ToUnicodeEx(k.vk, scan, state, buf, 7, 0x4, layout);
    if (n < 0) n = 1;  // dead key: the buffer holds its spacing form
    if (n <= 0 || buf[0] < 0x20) {
        const UINT c = MapVirtualKeyExW(k.vk, MAPVK_VK_TO_CHAR, layout) & 0xFFFF;
        if (c < 0x20) return {};
        return std::wstring(1, static_cast<wchar_t>(c));
    }
    return std::wstring(buf, std::min(n, 2));
}

// The layout's language as Windows' taskbar shows it: "ENG", "UKR", "DEU".
std::wstring languageCode(HKL layout) {
    const LCID lcid = MAKELCID(LOWORD(reinterpret_cast<uintptr_t>(layout)), SORT_DEFAULT);
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    wchar_t code[16] = {};
    if (!LCIDToLocaleName(lcid, name, LOCALE_NAME_MAX_LENGTH, 0) ||
        !GetLocaleInfoEx(name, LOCALE_SISO639LANGNAME2, code, 16)) {
        return L"Lang";
    }
    std::wstring s = code;
    for (wchar_t& c : s) c = static_cast<wchar_t>(towupper(c));
    return s;
}
}  // namespace

bool KeyboardPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_charFormat = m_surface.makeTextFormat(46, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_wordFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_iconFormat = m_surface.makeIconFormat(36);
    m_smallIconFormat = m_surface.makeIconFormat(20);
    return true;
}

void KeyboardPanel::shutdown() { m_surface.shutdown(); }

int KeyboardPanel::hitTest(float u, float v) const {
    const SwipePoint p = keyPoint(u, v);
    return keyAt(p.x, p.y);
}

SwipePoint KeyboardPanel::keyPoint(float u, float v) {
    return {(u * kWidth - kMargin) / kUnit, (v * kHeight - kMargin) / kUnit};
}

int KeyboardPanel::choiceAt(float u, float v, size_t count) {
    const SwipePoint p = keyPoint(u, v);
    if (count == 0 || p.y < 0 || p.y >= 1 || p.x < kChoicesLeft || p.x >= kChoicesLeft + kChoicesW) return -1;
    return static_cast<int>((p.x - kChoicesLeft) / kChoicesW * static_cast<float>(count));
}

void KeyboardPanel::drawChoices(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const float w = kChoicesW / static_cast<float>(s.choices.size());
    for (size_t i = 0; i < s.choices.size(); ++i) {
        const int n = static_cast<int>(i);
        const KeyDef slot{0, kChoicesLeft + w * static_cast<float>(i), 0, w, kChoicesH};
        const D2D1_RECT_F r = keyRect(slot);
        const float hover = n == s.hoverChoice ? 0.14f : 0.0f;
        brush->SetColor({kAccent.r, kAccent.g, kAccent.b, (n == s.chosen ? 0.38f : 0.14f) + hover});
        d2d->FillRoundedRectangle({r, 16, 16}, brush);
        brush->SetColor(kText);
        d2d->DrawText(s.choices[i].c_str(), static_cast<UINT32>(s.choices[i].size()), m_wordFormat.get(),
                      {r.left + 4, r.top, r.right - 4, r.bottom}, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void KeyboardPanel::drawTrail(const std::vector<SwipePoint>& trail) {
    if (trail.size() < 2) return;
    auto* d2d = m_surface.d2d();
    winrt::com_ptr<ID2D1Factory> factory;
    d2d->GetFactory(factory.put());
    if (!m_trailStyle) {
        D2D1_STROKE_STYLE_PROPERTIES style{};
        style.startCap = style.endCap = style.dashCap = D2D1_CAP_STYLE_ROUND;
        style.lineJoin = D2D1_LINE_JOIN_ROUND;
        style.miterLimit = 1;
        factory->CreateStrokeStyle(style, nullptr, 0, m_trailStyle.put());
    }
    // One shape rather than separate lines, which would show darker where they overlap.
    winrt::com_ptr<ID2D1PathGeometry> path;
    winrt::com_ptr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(path.put())) || FAILED(path->Open(sink.put()))) return;
    const auto pixel = [](SwipePoint p) { return D2D1_POINT_2F{kMargin + p.x * kUnit, kMargin + p.y * kUnit}; };
    sink->BeginFigure(pixel(trail.front()), D2D1_FIGURE_BEGIN_HOLLOW);
    for (size_t i = 1; i < trail.size(); ++i) sink->AddLine(pixel(trail[i]));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(sink->Close())) return;
    m_surface.brush()->SetColor({kAccent.r, kAccent.g, kAccent.b, 0.7f});
    d2d->DrawGeometry(path.get(), m_surface.brush(), 14, m_trailStyle.get());
}

void KeyboardPanel::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();

    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 36, 36}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 35, 35}, brush, 3);

    const HKL layout = s.layout ? reinterpret_cast<HKL>(s.layout) : GetKeyboardLayout(0);
    const auto& keys = keyboardKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        const KeyDef& k = keys[i];
        if (!s.choices.empty() && k.vk >= VK_F1 && k.vk <= VK_F12) continue;
        const uint8_t f = i < s.keys.size() ? s.keys[i] : 0;
        const D2D1_RECT_F r = keyRect(k);
        const D2D1_ROUNDED_RECT rr{r, 16, 16};

        D2D1_COLOR_F fill{1, 1, 1, (f & kHover) ? 0.18f : 0.075f};
        if (f & kLatched) fill = {kAccent.r, kAccent.g, kAccent.b, (f & kHover) ? 0.48f : 0.38f};
        if ((f & kDown) && !(f & kLatched)) fill = {kAccent.r, kAccent.g, kAccent.b, 0.62f};
        brush->SetColor(fill);
        d2d->FillRoundedRectangle(rr, brush);
        if (f & kLatched) {
            // Latched: accent outline and a small lock bar along the bottom edge.
            brush->SetColor(kAccent);
            d2d->DrawRoundedRectangle(rr, brush, 4);
            const float cx = (r.left + r.right) / 2;
            d2d->FillRoundedRectangle({{cx - 18, r.bottom - 14, cx + 18, r.bottom - 8}, 3, 3}, brush);
        }
        if (k.vk == VK_CAPITAL && s.caps) {
            brush->SetColor(kGood);
            d2d->FillEllipse({{r.right - 18, r.top + 18}, 7, 7}, brush);
        }

        const bool lit = (f & (kDown | kLatched)) != 0;
        brush->SetColor(lit || (f & kHover) ? kText : (k.label || k.icon ? kTextDim : kText));
        const D2D1_RECT_F textRect{r.left + 4, r.top, r.right - 4, r.bottom};
        if (k.icon) {
            d2d->DrawText(k.icon, static_cast<UINT32>(wcslen(k.icon)), m_iconFormat.get(), textRect, brush);
        } else if (k.kind == KeyKind::Language) {
            // Globe in the corner, the current language in the middle.
            const D2D1_RECT_F globeRect{r.left + 8, r.top + 6, r.left + 40, r.top + 36};
            d2d->DrawText(kIconGlobe, 1, m_smallIconFormat.get(), globeRect, brush);
            const std::wstring code = languageCode(layout);
            d2d->DrawText(code.c_str(), static_cast<UINT32>(code.size()), m_wordFormat.get(), textRect, brush);
        } else if (k.label) {
            d2d->DrawText(k.label, static_cast<UINT32>(wcslen(k.label)), m_wordFormat.get(), textRect, brush);
        } else {
            const std::wstring label = charLabel(k, layout, s.shift, s.caps);
            d2d->DrawText(label.c_str(), static_cast<UINT32>(label.size()), m_charFormat.get(), textRect, brush);
        }
    }
    if (!s.choices.empty()) drawChoices(s);
    for (const auto& trail : s.trails) drawTrail(trail);
}

bool KeyboardPanel::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* KeyboardPanel::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
