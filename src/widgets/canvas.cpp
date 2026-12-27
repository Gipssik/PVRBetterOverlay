#include "widgets/canvas.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace pd::widgets {

namespace {
D2D1_COLOR_F d2(const Rgba& c) { return {c.r, c.g, c.b, c.a}; }
D2D1_RECT_F inset(const D2D1_RECT_F& r, float by) { return {r.left + by, r.top + by, r.right - by, r.bottom - by}; }

// What a theme changes.
struct Theme {
    Rgba plate;               // panel color (alpha = how solid)
    float radius;             // panel corner radius
    Rgba border;              // hairline around the panel (alpha 0 = none)
    float borderWidth;
    float roundScale;         // how much of a requested radius is kept
    Rgba accent;
    const wchar_t* labelFamily;
    DWRITE_FONT_STRETCH labelStretch;
    const wchar_t* numberFamily;
    DWRITE_FONT_STRETCH numberStretch;
    int weightShift;          // added to weights above minWeight: lighter type
    int minWeight;            // nothing thinner
};

const Theme& theme(Style s) {
    static const Theme kThemes[kStyleCount] = {
        // Standard
        {{0.055f, 0.06f, 0.07f, 0.84f}, 10, {1, 1, 1, 0.07f}, 1.5f, 0.5f, {0.47f, 0.65f, 0.95f, 1}, L"Segoe UI",
         DWRITE_FONT_STRETCH_NORMAL, L"Bahnschrift", DWRITE_FONT_STRETCH_NORMAL, -200, 400},
        // Detailed
        {{0.02f, 0.035f, 0.06f, 0.90f}, 0, {1, 1, 1, 0}, 0, 0, {0.25f, 0.60f, 1.0f, 1}, L"Bahnschrift",
         DWRITE_FONT_STRETCH_SEMI_CONDENSED, L"Bahnschrift", DWRITE_FONT_STRETCH_SEMI_CONDENSED, -100, 400},
        // Large
        {{0, 0, 0, 0.92f}, 4, {0.30f, 0.32f, 0.35f, 1}, 2, 0.25f, {1.0f, 0.72f, 0.16f, 1}, L"Bahnschrift",
         DWRITE_FONT_STRETCH_SEMI_CONDENSED, L"Bahnschrift", DWRITE_FONT_STRETCH_CONDENSED, -100, 400},
        // Minimal
        {{0.07f, 0.075f, 0.09f, 0.80f}, 22, {1, 1, 1, 0}, 0, 0.8f, {0.50f, 0.78f, 0.95f, 1}, L"Segoe UI",
         DWRITE_FONT_STRETCH_NORMAL, L"Bahnschrift", DWRITE_FONT_STRETCH_NORMAL, -200, 400},
    };
    return kThemes[std::clamp(static_cast<int>(s), 0, kStyleCount - 1)];
}
}  // namespace

const wchar_t* styleName(Style style) {
    switch (style) {
        case Style::Standard: return L"Standard";
        case Style::Detailed: return L"Detailed";
        case Style::Large: return L"Large";
        case Style::Minimal: return L"Minimal";
    }
    return L"Standard";
}

const wchar_t* styleDescription(Style style) {
    switch (style) {
        case Style::Standard: return L"The usual numbers";
        case Style::Detailed: return L"Everything, compact";
        case Style::Large: return L"The key numbers, big";
        case Style::Minimal: return L"Just the numbers";
    }
    return L"";
}

const Metrics& metricsFor(Style style) {
    //                                 pad headTop headH rowH label value big  detail
    static const Metrics kMetrics[kStyleCount] = {
        {24, 16, 30, 50, 24, 30, 72, Detail::Normal},     // Standard
        {16, 10, 26, 38, 19, 24, 54, Detail::Full},       // Detailed
        {32, 22, 36, 66, 28, 42, 104, Detail::Essential}, // Large
        {18, 0, 0, 44, 20, 30, 64, Detail::Bare},         // Minimal
    };
    return kMetrics[std::clamp(static_cast<int>(style), 0, kStyleCount - 1)];
}

Rgba mix(const Rgba& a, const Rgba& b, float k) {
    k = std::clamp(k, 0.0f, 1.0f);
    return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k};
}

Rgba classColor(const std::string& carClass) {
    std::string lower;
    for (const char c : carClass) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (lower.find("hyper") != std::string::npos || lower.find("lmh") != std::string::npos ||
        lower.find("lmdh") != std::string::npos) {
        return {0.95f, 0.30f, 0.33f, 1};
    }
    if (lower.find("lmp2") != std::string::npos) return {0.30f, 0.55f, 1.0f, 1};
    if (lower.find("lmp3") != std::string::npos) return {0.70f, 0.45f, 1.0f, 1};
    if (lower.find("gt3") != std::string::npos) return {0.30f, 0.82f, 0.45f, 1};
    if (lower.find("gte") != std::string::npos) return {1.0f, 0.62f, 0.22f, 1};
    // Anything else: a hue from the name.
    const size_t h = std::hash<std::string>{}(carClass);
    const float hue = static_cast<float>(h % 360) / 60.0f;
    const float x = 1 - std::fabs(std::fmod(hue, 2.0f) - 1);
    Rgba c{0, 0, 0, 1};
    switch (static_cast<int>(hue)) {
        case 0: c = {1, x, 0, 1}; break;
        case 1: c = {x, 1, 0, 1}; break;
        case 2: c = {0, 1, x, 1}; break;
        case 3: c = {0, x, 1, 1}; break;
        case 4: c = {x, 0, 1, 1}; break;
        default: c = {1, 0, x, 1}; break;
    }
    return {0.35f + 0.6f * c.r, 0.35f + 0.6f * c.g, 0.35f + 0.6f * c.b, 1};
}

Rgba temperatureColor(float c, float ideal) {
    if (ideal <= 0) ideal = 85;
    const float t = (c - ideal) / 25.0f;  // -1 = 25 below the ideal ... +1 = 25 above
    if (t < -0.2f) return mix(colors::kCool, colors::kGood, (t + 1.0f) / 0.8f);
    if (t < 0.3f) return colors::kGood;
    if (t < 0.7f) return mix(colors::kGood, colors::kWarn, (t - 0.3f) / 0.4f);
    return mix(colors::kWarn, colors::kBad, (t - 0.7f) / 0.5f);
}

void Canvas::begin(Style style, bool transparent, float opacity) {
    m_style = style;
    m_transparent = transparent;
    if (m_surface) {
        m_surface->beginDraw();
    } else {
        d2d()->SetTransform(D2D1::Matrix3x2F::Identity());
        d2d()->Clear(D2D1_COLOR_F{0, 0, 0, 0});
    }
    m_layer = opacity < 0.999f;
    if (m_layer) {
        d2d()->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                D2D1::IdentityMatrix(), std::clamp(opacity, 0.0f, 1.0f)),
                         nullptr);
    }
}

void Canvas::dropOpacity() {
    if (m_layer) d2d()->PopLayer();
    m_layer = false;
}

bool Canvas::end() {
    dropOpacity();
    return m_surface ? m_surface->endDraw() : true;
}

Rgba Canvas::accent() const { return theme(m_style).accent; }

float Canvas::round(float radius) const { return radius * theme(m_style).roundScale; }

// Stacked rounded rectangles, each a little smaller, so the alpha builds up from almost nothing at the edge
// to `target` inside the feather band: an edge that fades into the scene.
void Canvas::feathered(const D2D1_RECT_F& r, const Rgba& color, float target, float feather, float radius) {
    auto* brush = this->brush();
    constexpr int kSteps = 12;
    const float each = 1.0f - std::pow(1.0f - target, 1.0f / kSteps);
    for (int i = 0; i < kSteps; ++i) {
        const float by = feather * i / kSteps;
        const D2D1_RECT_F ri = inset(r, by);
        const float rr = std::max(2.0f, radius - by * 0.5f);
        brush->SetColor(d2(color.withAlpha(each)));
        d2d()->FillRoundedRectangle({ri, rr, rr}, brush);
    }
}

void Canvas::plate(const D2D1_RECT_F& rect) {
    const Theme& t = theme(m_style);
    // A little in from the canvas edge, so the edge is anti-aliased instead of cut by the texture's border.
    const D2D1_RECT_F r = inset(rect, 2);
    if (m_transparent) {
        // Just enough darkness to ground the content, with a wide fade so there's no visible edge.
        feathered(r, {0, 0, 0, 1}, 0.30f, std::min({(r.right - r.left) * 0.25f, (r.bottom - r.top) * 0.35f, 70.0f}), 36);
        return;
    }
    auto* brush = this->brush();
    brush->SetColor(d2(t.plate));
    if (t.radius > 0) {
        d2d()->FillRoundedRectangle({r, t.radius, t.radius}, brush);
    } else {
        d2d()->FillRectangle(r, brush);
    }
    if (t.border.a > 0) {
        const D2D1_RECT_F b = inset(r, t.borderWidth / 2);
        brush->SetColor(d2(t.border));
        d2d()->DrawRoundedRectangle({b, t.radius, t.radius}, brush, t.borderWidth);
    }
    if (m_style == Style::Detailed) {
        // The accent strip along the top.
        brush->SetColor(d2(t.accent));
        d2d()->FillRectangle({r.left, r.top, r.right, r.top + 4}, brush);
    }
}

void Canvas::halo(const D2D1_RECT_F& r, float alpha) {
    const float w = r.right - r.left, h = r.bottom - r.top;
    feathered(r, {0, 0, 0, 1}, alpha, std::min(w, h) * 0.3f, std::min(w, h) * 0.5f);
}

void Canvas::heading(const std::wstring& s, const D2D1_RECT_F& r) {
    const float size = r.bottom - r.top;
    if (m_style == Style::Detailed) {
        // A short accent tick in front, white condensed type.
        fill({r.left, r.top + size * 0.22f, r.left + 4, r.bottom - size * 0.18f}, accent());
        text(s, {r.left + 14, r.top, r.right, r.bottom}, size * 0.78f, colors::kText, Align::Left, Font::Label,
             DWRITE_FONT_WEIGHT_SEMI_BOLD);
        return;
    }
    const Rgba c = m_style == Style::Large ? Rgba{0.62f, 0.64f, 0.68f, 1} : colors::kDim;
    text(s, r, size * 0.72f, c, Align::Left, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

void Canvas::title(const std::wstring& s, const std::wstring& note, const Rgba& noteColor, Font noteFont) {
    const Metrics& m = metrics();
    if (m.headH <= 0) return;
    const D2D1_RECT_F r{m.pad, m.headTop, width() - m.pad, m.headTop + m.headH};
    heading(s, r);
    if (!note.empty()) text(note, r, m.headH * 0.66f, noteColor, Align::Right, noteFont, DWRITE_FONT_WEIGHT_NORMAL);
}

void Canvas::separator(float x0, float x1, float y, float alpha) {
    winrt::com_ptr<ID2D1GradientStopCollection> stops;
    const Rgba c = colors::kText;
    const D2D1_GRADIENT_STOP s[] = {{0, {c.r, c.g, c.b, 0}}, {0.15f, {c.r, c.g, c.b, alpha}}, {0.85f, {c.r, c.g, c.b, alpha}},
                                    {1, {c.r, c.g, c.b, 0}}};
    d2d()->CreateGradientStopCollection(s, 4, stops.put());
    winrt::com_ptr<ID2D1LinearGradientBrush> brush;
    d2d()->CreateLinearGradientBrush({{x0, 0}, {x1, 0}}, stops.get(), brush.put());
    d2d()->FillRectangle({x0, y - 0.75f, x1, y + 0.75f}, brush.get());
}

void Canvas::fill(const D2D1_RECT_F& r, const Rgba& color, float radius) {
    auto* brush = this->brush();
    radius = round(radius);
    if (m_transparent && color.a > 0.3f) {
        // Ground solid shapes with a soft halo.
        brush->SetColor({0, 0, 0, 0.22f * color.a});
        d2d()->FillRoundedRectangle({inset(r, -3), radius + 3, radius + 3}, brush);
    }
    brush->SetColor(d2(color));
    if (radius > 0) {
        d2d()->FillRoundedRectangle({r, radius, radius}, brush);
    } else {
        d2d()->FillRectangle(r, brush);
    }
}

void Canvas::outline(const D2D1_RECT_F& r, const Rgba& color, float width, float radius) {
    auto* brush = this->brush();
    brush->SetColor(d2(color));
    radius = round(radius);
    d2d()->DrawRoundedRectangle({r, radius, radius}, brush, width);
}

void Canvas::bar(const D2D1_RECT_F& r, float fraction, const Rgba& color, bool vertical, float radius) {
    fraction = std::clamp(std::isfinite(fraction) ? fraction : 0.0f, 0.0f, 1.0f);
    fill(r, {1, 1, 1, 0.08f}, radius);
    if (fraction <= 0) return;
    D2D1_RECT_F f = r;
    if (vertical) {
        f.top = r.bottom - (r.bottom - r.top) * fraction;
    } else {
        f.right = r.left + (r.right - r.left) * fraction;
    }
    const float rr = std::min(radius, std::min(f.right - f.left, f.bottom - f.top) * 0.5f);
    fill(f, color, rr);
}

void Canvas::line(D2D1_POINT_2F a, D2D1_POINT_2F b, const Rgba& color, float width) {
    auto* brush = this->brush();
    if (m_transparent) {
        brush->SetColor({0, 0, 0, 0.25f * color.a});
        d2d()->DrawLine(a, b, brush, width + 5);
    }
    brush->SetColor(d2(color));
    d2d()->DrawLine(a, b, brush, width);
}

void Canvas::polyline(const std::vector<D2D1_POINT_2F>& points, const Rgba& color, float width) {
    if (points.size() < 2) return;
    winrt::com_ptr<ID2D1Factory> factory;
    d2d()->GetFactory(factory.put());
    winrt::com_ptr<ID2D1PathGeometry> path;
    if (FAILED(factory->CreatePathGeometry(path.put()))) return;
    winrt::com_ptr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(sink.put()))) return;
    sink->BeginFigure(points.front(), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLines(points.data() + 1, static_cast<UINT32>(points.size() - 1));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    auto* brush = this->brush();
    if (m_transparent) {
        brush->SetColor({0, 0, 0, 0.22f * color.a});
        d2d()->DrawGeometry(path.get(), brush, width + 5);
    }
    brush->SetColor(d2(color));
    d2d()->DrawGeometry(path.get(), brush, width);
}

void Canvas::polygon(const std::vector<D2D1_POINT_2F>& points, const Rgba& color) {
    if (points.size() < 3) return;
    winrt::com_ptr<ID2D1Factory> factory;
    d2d()->GetFactory(factory.put());
    winrt::com_ptr<ID2D1PathGeometry> path;
    if (FAILED(factory->CreatePathGeometry(path.put()))) return;
    winrt::com_ptr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(sink.put()))) return;
    sink->BeginFigure(points.front(), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLines(points.data() + 1, static_cast<UINT32>(points.size() - 1));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    auto* brush = this->brush();
    if (m_transparent) {
        brush->SetColor({0, 0, 0, 0.22f * color.a});
        d2d()->DrawGeometry(path.get(), brush, 5);
    }
    brush->SetColor(d2(color));
    d2d()->FillGeometry(path.get(), brush);
}

void Canvas::circle(D2D1_POINT_2F c, float radius, const Rgba& color) {
    auto* brush = this->brush();
    brush->SetColor(d2(color));
    d2d()->FillEllipse({c, radius, radius}, brush);
}

void Canvas::ring(D2D1_POINT_2F c, float radius, const Rgba& color, float width) {
    auto* brush = this->brush();
    if (m_transparent) {
        brush->SetColor({0, 0, 0, 0.22f * color.a});
        d2d()->DrawEllipse({c, radius, radius}, brush, width + 5);
    }
    brush->SetColor(d2(color));
    d2d()->DrawEllipse({c, radius, radius}, brush, width);
}

void Canvas::rotatedRect(D2D1_POINT_2F c, float w, float h, float degrees, const Rgba& color, float radius) {
    D2D1_MATRIX_3X2_F old;
    d2d()->GetTransform(&old);
    d2d()->SetTransform(D2D1::Matrix3x2F::Rotation(degrees, c) * old);
    fill({c.x - w / 2, c.y - h / 2, c.x + w / 2, c.y + h / 2}, color, radius);
    d2d()->SetTransform(old);
}

void Canvas::glow(const D2D1_RECT_F& r, const Rgba& c) {
    winrt::com_ptr<ID2D1GradientStopCollection> stops;
    const D2D1_GRADIENT_STOP s[] = {{0, {c.r, c.g, c.b, c.a}}, {1, {c.r, c.g, c.b, 0}}};
    d2d()->CreateGradientStopCollection(s, 2, stops.put());
    winrt::com_ptr<ID2D1RadialGradientBrush> brush;
    const D2D1_POINT_2F center{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    d2d()->CreateRadialGradientBrush({center, {0, 0}, (r.right - r.left) / 2, (r.bottom - r.top) / 2}, stops.get(),
                                     brush.put());
    d2d()->FillEllipse({center, (r.right - r.left) / 2, (r.bottom - r.top) / 2}, brush.get());
}

IDWriteTextFormat* Canvas::format(float size, Font font, DWRITE_FONT_WEIGHT weight, Align align) {
    const Theme& t = theme(m_style);
    const int asked = static_cast<int>(weight);
    // Without a panel behind it, thin type gets lost: nothing below medium.
    const int minWeight = m_transparent ? std::max(t.minWeight, 500) : t.minWeight;
    const int w = std::clamp(asked > minWeight ? std::max(minWeight, asked + t.weightShift) : minWeight, 300, 900);
    const auto key = std::make_tuple(static_cast<int>(size * 4), static_cast<int>(font), w, static_cast<int>(align),
                                     static_cast<int>(m_style));
    auto it = m_formats.find(key);
    if (it != m_formats.end()) return it->second.get();
    const bool number = font == Font::Number;
    winrt::com_ptr<IDWriteTextFormat> f;
    winrt::check_hresult(m_target.dwrite->CreateTextFormat(
        number ? t.numberFamily : t.labelFamily, nullptr, static_cast<DWRITE_FONT_WEIGHT>(w), DWRITE_FONT_STYLE_NORMAL,
        number ? t.numberStretch : t.labelStretch, size, L"en-us", f.put()));
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    f->SetTextAlignment(align == Align::Left    ? DWRITE_TEXT_ALIGNMENT_LEADING
                        : align == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                : DWRITE_TEXT_ALIGNMENT_CENTER);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    // Long names end in an ellipsis instead of spilling over the next column.
    winrt::com_ptr<IDWriteInlineObject> ellipsis;
    m_target.dwrite->CreateEllipsisTrimmingSign(f.get(), ellipsis.put());
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    f->SetTrimming(&trimming, ellipsis.get());
    return m_formats.emplace(key, f).first->second.get();
}

float Canvas::measure(const std::wstring& s, float size, Font font, DWRITE_FONT_WEIGHT weight) {
    winrt::com_ptr<IDWriteTextLayout> layout;
    m_target.dwrite->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), format(size, font, weight, Align::Left),
                                         4000, 1000, layout.put());
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.width;
}

void Canvas::text(const std::wstring& s, const D2D1_RECT_F& r, float size, const Rgba& color, Align align, Font font,
                  DWRITE_FONT_WEIGHT weight) {
    if (s.empty()) return;
    auto* brush = this->brush();
    IDWriteTextFormat* f = format(size, font, weight, align);
    const auto n = static_cast<UINT32>(s.size());
    if (m_transparent) {
        // No panel behind: a soft dark halo all around keeps it readable over anything.
        brush->SetColor({0, 0, 0, (size < 30 ? 0.16f : 0.24f) * color.a});
        const float k = std::max(1.0f, size * 0.045f);
        const float offsets[][2] = {{-k, 0}, {k, 0}, {0, -k}, {0, k}, {-k, -k}, {k, k}, {-k, k}, {k, -k}};
        for (const auto& o : offsets) {
            d2d()->DrawText(s.c_str(), n, f, {r.left + o[0], r.top + o[1], r.right + o[0], r.bottom + o[1]}, brush);
        }
    }
    brush->SetColor(d2(color));
    d2d()->DrawText(s.c_str(), n, f, r, brush);
}

}  // namespace pd::widgets
