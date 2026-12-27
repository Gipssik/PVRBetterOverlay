#pragma once

// Drawing helpers shared by the widgets, on top of a UiSurface (Direct2D / DirectWrite).
//
// A widget asks for a plate, a heading, text, bars; the theme decides how they read. Themes differ in how much
// a widget shows and how much room it takes (Metrics), and in their look:
//   Standard  the usual: headings, the main numbers and a few details. A dark panel with small corners.
//   Detailed  everything there is, packed tighter, smaller type. Square panels with an accent strip, condensed
//             type, like TV race graphics.
//   Large     only what matters, in big type with room around it, to read at a glance. Black, framed,
//             condensed digits and an amber accent, like a dash display.
//   Minimal   just the numbers, no headings, as small as it gets. Soft rounded panels.
// Each comes with a panel or transparent: no panel, the content floats with a soft dark halo behind text and
// shapes. Numbers use Bahnschrift (DIN-like, tabular).

#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "uisurface.h"

namespace pd::widgets {

enum class Style { Standard, Detailed, Large, Minimal };
inline constexpr int kStyleCount = 4;
const wchar_t* styleName(Style style);
const wchar_t* styleDescription(Style style);

// How much a theme shows.
enum class Detail {
    Bare,       // the main number(s) only
    Essential,  // the main numbers and what they mean
    Normal,     // plus the usual details
    Full,       // everything there is
};

// Sizes in canvas pixels a widget lays itself out with, by theme.
struct Metrics {
    float pad;      // content inset from the panel's edge
    float headTop;  // where the heading row starts
    float headH;    // the heading row's height (0: no heading, content starts at pad)
    float rowH;     // a label / value row
    float label;    // label type
    float value;    // values in rows
    float big;      // a widget's main number
    Detail detail;
    float top() const { return headH > 0 ? headTop + headH + pad * 0.5f : pad; }  // first content row
};
const Metrics& metricsFor(Style style);

struct Rgba {
    float r = 1, g = 1, b = 1, a = 1;
    Rgba withAlpha(float alpha) const { return {r, g, b, a * alpha}; }
};

namespace colors {
inline constexpr Rgba kText{0.94f, 0.95f, 0.97f, 1};
inline constexpr Rgba kDim{0.64f, 0.67f, 0.73f, 1};
inline constexpr Rgba kFaint{0.64f, 0.67f, 0.73f, 0.45f};
inline constexpr Rgba kGood{0.38f, 0.82f, 0.52f, 1};
inline constexpr Rgba kWarn{0.98f, 0.76f, 0.30f, 1};
inline constexpr Rgba kBad{0.96f, 0.40f, 0.38f, 1};
inline constexpr Rgba kCool{0.44f, 0.67f, 0.98f, 1};   // cold tyres, laps behind
inline constexpr Rgba kPurple{0.74f, 0.52f, 0.98f, 1}; // personal best
}  // namespace colors

// A stable color for a car class: the usual endurance colors for known names, else from the name's hash.
Rgba classColor(const std::string& carClass);
// Blue (cold) -> green (ideal) -> yellow -> red (hot) for a temperature against its ideal.
Rgba temperatureColor(float celsius, float ideal);
Rgba mix(const Rgba& a, const Rgba& b, float k);

enum class Font { Label, Number };
enum class Align { Left, Center, Right };

// Where a Canvas draws when it isn't a widget's own surface (thumbnails in the Plugins sheet): the caller has
// begun drawing into a target of this size.
struct CanvasTarget {
    ID2D1DeviceContext* d2d = nullptr;
    ID2D1SolidColorBrush* brush = nullptr;
    IDWriteFactory* dwrite = nullptr;
    float width = 0, height = 0;
};

class Canvas {
public:
    explicit Canvas(UiSurface& surface)
        : m_surface(&surface), m_target{surface.d2d(), surface.brush(), surface.dwrite(), static_cast<float>(surface.width()),
                                         static_cast<float>(surface.height())} {}
    explicit Canvas(const CanvasTarget& target) : m_target(target) {}

    // Starts a frame: clears to transparent and fades everything by `opacity`.
    void begin(Style style, bool transparent, float opacity);
    // Stops fading what's drawn from here on (host marks drawn over a widget).
    void dropOpacity();
    // Ends the frame and commits it to the swapchain. False on failure.
    bool end();

    Style style() const { return m_style; }
    bool transparent() const { return m_transparent; }
    const Metrics& metrics() const { return metricsFor(m_style); }
    Detail detail() const { return metrics().detail; }
    bool shows(Detail d) const { return detail() >= d; }
    float width() const { return m_target.width; }
    float height() const { return m_target.height; }
    // The theme's accent (your row, your car, steering).
    Rgba accent() const;
    // A corner radius as the theme rounds things (square in Broadcast).
    float round(float radius) const;

    // The widget's background panel, in the current theme (transparent: nothing but a faint shade).
    void plate(const D2D1_RECT_F& r);
    // A soft dark shade fading out from the middle: the transparent backdrop, for round things like the radar.
    void halo(const D2D1_RECT_F& r, float alpha = 0.30f);
    // A widget's title, top left of `r`.
    void heading(const std::wstring& text, const D2D1_RECT_F& r);
    // The title in the theme's heading row (none in Minimal), with an optional note at its right end.
    void title(const std::wstring& text, const std::wstring& note = L"", const Rgba& noteColor = colors::kDim,
               Font noteFont = Font::Label);
    // A thin separator line (horizontal), fading toward its ends.
    void separator(float x0, float x1, float y, float alpha = 0.12f);

    void fill(const D2D1_RECT_F& r, const Rgba& color, float radius = 0);
    void outline(const D2D1_RECT_F& r, const Rgba& color, float width, float radius = 0);
    // A bar filled `fraction` (0..1) from the left (or the bottom when vertical), on a faint track.
    void bar(const D2D1_RECT_F& r, float fraction, const Rgba& color, bool vertical = false, float radius = 3);
    void line(D2D1_POINT_2F a, D2D1_POINT_2F b, const Rgba& color, float width);
    void polyline(const std::vector<D2D1_POINT_2F>& points, const Rgba& color, float width);
    // A filled shape.
    void polygon(const std::vector<D2D1_POINT_2F>& points, const Rgba& color);
    void circle(D2D1_POINT_2F c, float radius, const Rgba& color);
    void ring(D2D1_POINT_2F c, float radius, const Rgba& color, float width);
    // A rounded rectangle centered at `c`, rotated by `degrees` (radar cars).
    void rotatedRect(D2D1_POINT_2F c, float w, float h, float degrees, const Rgba& color, float radius);
    // A soft glow (radial falloff) for highlights such as the radar's overlap warnings.
    void glow(const D2D1_RECT_F& r, const Rgba& color);

    // Text in a box, vertically centered; too long ends in an ellipsis. The theme lightens `weight` a little.
    void text(const std::wstring& s, const D2D1_RECT_F& r, float size, const Rgba& color, Align align = Align::Left,
              Font font = Font::Label, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_SEMI_BOLD);
    float measure(const std::wstring& s, float size, Font font = Font::Label,
                  DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_SEMI_BOLD);

    ID2D1DeviceContext* d2d() const { return m_target.d2d; }

private:
    IDWriteTextFormat* format(float size, Font font, DWRITE_FONT_WEIGHT weight, Align align);
    void feathered(const D2D1_RECT_F& r, const Rgba& color, float target, float feather, float radius);
    ID2D1SolidColorBrush* brush() const { return m_target.brush; }

    UiSurface* m_surface = nullptr;
    CanvasTarget m_target;
    Style m_style = Style::Standard;
    bool m_transparent = false;
    bool m_layer = false;
    std::map<std::tuple<int, int, int, int, int>, winrt::com_ptr<IDWriteTextFormat>> m_formats;
};

}  // namespace pd::widgets
