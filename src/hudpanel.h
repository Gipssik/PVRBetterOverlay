#pragma once

// Small indicators that stay in the middle of the view (head-locked), not interactive:
//   - hands-free mode's progress rings while both volume buttons are held: the inner ring fills over the first
//     second (let go then and the overlay shows / hides), the outer one over the next two (then it holds down);
//     the icon in the middle says which;
//   - the headset's volume for a moment after it changed (the volume buttons, Windows), like Pimax's own overlay.

#include "uisurface.h"

namespace pd {

class HudPanel {
public:
    static constexpr int kRingSize = 360;
    static constexpr int kVolumeWidth = 720, kVolumeHeight = 140;

    struct Ring {
        float inner = 0, outer = 0;  // 0..1
        bool toggleArmed = false;    // inner ring full: letting go toggles the overlay
        bool holding = false;        // outer ring full: held down
        bool overlayShown = true;    // what toggling does: hide (shown) or show
        bool operator==(const Ring&) const = default;
    };
    struct Volume {
        int percent = 0;
        bool muted = false;
        bool operator==(const Volume&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    bool updateRing(const Ring& ring);
    bool updateVolume(const Volume& volume);
    pvrTextureSwapChain ringChain() const { return m_ring.chain(); }
    ID3D11ShaderResourceView* ringSrv() const { return m_ring.srv(); }
    pvrTextureSwapChain volumeChain() const { return m_volume.chain(); }
    ID3D11ShaderResourceView* volumeSrv() const { return m_volume.srv(); }

    ID3D11Texture2D* drawRingPreview(const Ring& ring);
    ID3D11Texture2D* drawVolumePreview(const Volume& volume);

private:
    void drawRing(const Ring& r);
    void drawVolume(const Volume& v);
    void arc(float cx, float cy, float radius, float fraction, float width, const D2D1_COLOR_F& color);

    UiSurface m_ring, m_volume;
    winrt::com_ptr<IDWriteTextFormat> m_ringIcon, m_volumeIcon, m_volumeText;
    Ring m_ringDrawn;
    Volume m_volumeDrawn;
    bool m_ringImage = false, m_volumeImage = false;
};

}  // namespace pd
