#include "hudpanel.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace pd {

namespace {
const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.82f};
const D2D1_COLOR_F kTrack{1, 1, 1, 0.16f};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kDone{0.55f, 0.85f, 1.0f, 1};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
constexpr float kPi = 3.14159265f;
}  // namespace

bool HudPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_ring.initialize(session, device, context, kRingSize, kRingSize)) return false;
    if (!m_volume.initialize(session, device, context, kVolumeWidth, kVolumeHeight)) return false;
    m_ringIcon = m_ring.makeIconFormat(110);
    m_volumeIcon = m_volume.makeIconFormat(60);
    m_volumeText = m_volume.makeTextFormat(46, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    return true;
}

void HudPanel::shutdown() {
    m_ring.shutdown();
    m_volume.shutdown();
}

// A ring from 12 o'clock, clockwise, `fraction` of the way round.
void HudPanel::arc(float cx, float cy, float radius, float fraction, float width, const D2D1_COLOR_F& color) {
    auto* d2d = m_ring.d2d();
    auto* brush = m_ring.brush();
    brush->SetColor(color);
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    if (fraction <= 0) return;
    if (fraction >= 0.999f) {
        d2d->DrawEllipse({{cx, cy}, radius, radius}, brush, width);
        return;
    }
    winrt::com_ptr<ID2D1Factory> factory;
    d2d->GetFactory(factory.put());
    winrt::com_ptr<ID2D1PathGeometry> path;
    if (FAILED(factory->CreatePathGeometry(path.put()))) return;
    winrt::com_ptr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(sink.put()))) return;
    const float angle = fraction * 2 * kPi;
    sink->BeginFigure({cx, cy - radius}, D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddArc({{cx + radius * std::sin(angle), cy - radius * std::cos(angle)},
                  {radius, radius},
                  0,
                  D2D1_SWEEP_DIRECTION_CLOCKWISE,
                  fraction > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    winrt::com_ptr<ID2D1StrokeStyle> round;
    D2D1_STROKE_STYLE_PROPERTIES props{};
    props.startCap = props.endCap = D2D1_CAP_STYLE_ROUND;
    factory->CreateStrokeStyle(props, nullptr, 0, round.put());
    d2d->DrawGeometry(path.get(), brush, width, round.get());
}

void HudPanel::drawRing(const Ring& r) {
    auto* d2d = m_ring.d2d();
    auto* brush = m_ring.brush();
    m_ring.beginDraw();
    const float c = kRingSize / 2.0f;
    brush->SetColor(kBackground);
    d2d->FillEllipse({{c, c}, 172, 172}, brush);

    // Inner ring: the first second. Outer ring: the next two, once the first is full.
    brush->SetColor(kTrack);
    d2d->DrawEllipse({{c, c}, 112, 112}, brush, 16);
    arc(c, c, 112, r.inner, 16, r.toggleArmed ? kDone : kAccent);
    if (r.toggleArmed || r.holding) {
        brush->SetColor(kTrack);
        d2d->DrawEllipse({{c, c}, 148, 148}, brush, 12);
        arc(c, c, 148, r.outer, 12, r.holding ? kDone : kAccent);
    }

    // What letting go now does.
    const wchar_t* icon = r.holding ? L"" : r.overlayShown ? L"" : L"";  // Move / Hide / View
    brush->SetColor(r.toggleArmed || r.holding ? kText : kTextDim);
    d2d->DrawText(icon, 1, m_ringIcon.get(), {c - 80, c - 80, c + 80, c + 80}, brush);
}

void HudPanel::drawVolume(const Volume& v) {
    auto* d2d = m_volume.d2d();
    auto* brush = m_volume.brush();
    m_volume.beginDraw();
    const float w = kVolumeWidth, h = kVolumeHeight;
    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, w, h}, h / 2, h / 2}, brush);

    const wchar_t* icon = v.muted || v.percent == 0 ? L""  // Mute
                          : v.percent < 34          ? L""
                          : v.percent < 67          ? L""
                                                    : L"";
    brush->SetColor(kText);
    d2d->DrawText(icon, 1, m_volumeIcon.get(), {30, 0, 130, h}, brush);

    const float left = 150, right = w - 220, y = h / 2;
    brush->SetColor(kTrack);
    d2d->FillRoundedRectangle({{left, y - 8, right, y + 8}, 8, 8}, brush);
    const float level = v.muted ? 0.0f : std::clamp(v.percent, 0, 100) / 100.0f;
    if (level > 0) {
        brush->SetColor(kAccent);
        d2d->FillRoundedRectangle({{left, y - 8, std::max(left + 16, left + (right - left) * level), y + 8}, 8, 8}, brush);
    }
    const std::wstring text = v.muted ? std::wstring(L"Muted") : std::to_wstring(v.percent) + L"%";
    brush->SetColor(v.muted ? kTextDim : kText);
    d2d->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_volumeText.get(), {right + 10, 0, w - 40, h}, brush);
}

bool HudPanel::updateRing(const Ring& ring) {
    if (m_ringImage && ring == m_ringDrawn) return true;
    drawRing(ring);
    if (!m_ring.endDraw()) return m_ringImage;
    m_ringDrawn = ring;
    m_ringImage = true;
    return true;
}

bool HudPanel::updateVolume(const Volume& volume) {
    if (m_volumeImage && volume == m_volumeDrawn) return true;
    drawVolume(volume);
    if (!m_volume.endDraw()) return m_volumeImage;
    m_volumeDrawn = volume;
    m_volumeImage = true;
    return true;
}

ID3D11Texture2D* HudPanel::drawRingPreview(const Ring& ring) {
    drawRing(ring);
    m_ring.endDraw();
    return m_ring.canvas();
}

ID3D11Texture2D* HudPanel::drawVolumePreview(const Volume& volume) {
    drawVolume(volume);
    m_volume.endDraw();
    return m_volume.canvas();
}

}  // namespace pd
