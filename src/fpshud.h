#pragma once

// The FPS counter: a small plate in a corner of the view, head-locked, shown over games too.
//   90 FPS
//   11.1 ms  SS         (SS while Pimax Smart Smoothing fills in frames)
// Both lines are flush with the plate's outer side (left in a left corner, right in a right one).
// Drawn with Direct2D, only when the text changes. The overlay samples the frame rate and places the quad.

#include <string>

#include "uisurface.h"

namespace pd {

class FpsHud {
public:
    static constexpr int kWidth = 360;
    static constexpr int kHeight = 150;

    struct State {
        std::wstring fps;         // "90", or "–" while nothing is known yet
        std::wstring frameTime;   // "11.1 ms"
        bool smoothing = false;   // Smart Smoothing is active
        int tone = 0;             // 0 good, 1 warning, 2 bad (see fpsTone), -1 unknown
        bool alignRight = false;  // in a right corner: both lines flush right
        bool operator==(const State&) const = default;
    };

    // With a null session only the canvas is created (for previews without a headset).
    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    // Redraws and commits a new image if the state changed. Returns true once an image exists.
    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }

private:
    void draw(const State& s);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_numberFormat, m_unitFormat, m_detailFormat, m_badgeFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
