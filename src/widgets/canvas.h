#pragma once

// Drawing helpers shared by the widgets, on top of a UiSurface (Direct2D / DirectWrite).
//
// A widget asks for a plate, a heading, text, bars; the theme decides how they read:
//   Minimal     a dark, slightly see-through panel with small corners and a hairline edge, light type
//   Broadcast   square dark panels with an accent strip on top and condensed type, like TV race graphics
//   Instrument  black, framed, condensed digits and an amber accent, like a dash display
//   Float       no panel at all: content floats with a soft dark halo behind text and shapes
// Numbers use Bahnschrift (DIN-like, tabular).

#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "uisurface.h"

namespace pd::widgets {

enum class Style { Minimal, Broadcast, Instrument, Float };
inline constexpr int kStyleCount = 4;
const wchar_t* styleName(Style style);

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

class Canvas {
public:
    explicit Canvas(UiSurface& surface) : m_surface(surface) {}

    // Starts a frame: clears to transparent and fades everything by `opacity`.
    void begin(Style style, float opacity);
    // Stops fading what's drawn from here on (host marks drawn over a widget).
    void dropOpacity();
    // Ends the frame and commits it to the swapchain. False on failure.
    bool end();

    Style style() const { return m_style; }
    float width() const { return static_cast<float>(m_surface.width()); }
    float height() const { return static_cast<float>(m_surface.height()); }
    // The theme's accent (your row, your car, steering).
    Rgba accent() const;
    // A corner radius as the theme rounds things (square in Broadcast).
    float round(float radius) const;

    // The widget's background panel, in the current theme (nothing in Float but a faint shade).
    void plate(const D2D1_RECT_F& r);
    // A soft dark shade fading out from the middle: Float's backdrop, for round things like the radar.
    void halo(const D2D1_RECT_F& r, float alpha = 0.30f);
    // A widget's title, top left of `r`.
    void heading(const std::wstring& text, const D2D1_RECT_F& r);
    // A thin separator line (horizontal), fading toward its ends.
    void separator(float x0, float x1, float y, float alpha = 0.12f);

    void fill(const D2D1_RECT_F& r, const Rgba& color, float radius = 0);
    void outline(const D2D1_RECT_F& r, const Rgba& color, float width, float radius = 0);
    // A bar filled `fraction` (0..1) from the left (or the bottom when vertical), on a faint track.
    void bar(const D2D1_RECT_F& r, float fraction, const Rgba& color, bool vertical = false, float radius = 3);
    void line(D2D1_POINT_2F a, D2D1_POINT_2F b, const Rgba& color, float width);
    void polyline(const std::vector<D2D1_POINT_2F>& points, const Rgba& color, float width);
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

    ID2D1DeviceContext* d2d() const { return m_surface.d2d(); }

private:
    IDWriteTextFormat* format(float size, Font font, DWRITE_FONT_WEIGHT weight, Align align);
    void feathered(const D2D1_RECT_F& r, const Rgba& color, float target, float feather, float radius);

    UiSurface& m_surface;
    Style m_style = Style::Minimal;
    bool m_layer = false;
    std::map<std::tuple<int, int, int, int, int>, winrt::com_ptr<IDWriteTextFormat>> m_formats;
};

}  // namespace pd::widgets
