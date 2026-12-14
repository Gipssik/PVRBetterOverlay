#pragma once

// What the built-in widgets lay themselves out with. A theme's Metrics set the type and the rows, its Detail
// what a widget shows; sizes are worked out from the Metrics alone, so canvasSize() and draw() agree.

#include <cwchar>
#include <string>

#include "widgets/widget.h"

namespace pd::widgets::kit {

inline std::wstring fmt(const wchar_t* format, double v) {
    wchar_t buf[64];
    swprintf(buf, 64, format, v);
    return buf;
}

inline D2D1_RECT_F full(const Canvas& cv) { return {0, 0, cv.width(), cv.height()}; }

// One value per theme, in Style order.
template <class T>
T pick(Style s, T standard, T detailed, T large, T minimal) {
    switch (s) {
        case Style::Detailed: return detailed;
        case Style::Large: return large;
        case Style::Minimal: return minimal;
        default: return standard;
    }
}

// How a theme scales the small things (gaps, bars, icons): 1 in Standard.
inline float scale(const Metrics& m) { return m.value / 30.0f; }
// Room left under the last row.
inline float tail(const Metrics& m) { return m.pad * 0.6f; }

inline int px(float v) { return static_cast<int>(v + 0.5f); }

// A label on the left and its value on the right, one theme row tall (or `height`).
inline void row(Canvas& cv, const std::wstring& label, const std::wstring& value, float x0, float x1, float y,
                const Rgba& color, float valueScale = 1.0f, float height = 0) {
    const Metrics& m = cv.metrics();
    const float h = height > 0 ? height : m.rowH;
    cv.text(label, {x0, y, x1, y + h}, m.label, colors::kDim, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_NORMAL);
    cv.text(value, {x0, y, x1, y + h}, m.value * valueScale, color, Align::Right, Font::Number, DWRITE_FONT_WEIGHT_NORMAL);
}

// A small outlined tag ("PIT", "LIM", "SS").
inline void tag(Canvas& cv, const wchar_t* text, const D2D1_RECT_F& r, const Rgba& color) {
    cv.outline(r, color, 1.5f, 4);
    cv.text(text, r, (r.bottom - r.top) * 0.62f, color, Align::Center, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

}  // namespace pd::widgets::kit
