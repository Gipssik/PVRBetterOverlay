#pragma once

// The virtual keyboard that opens below the toolbar (Keyboard button). Character keys are labeled with
// what they type in the foreground window's Windows input language. Interaction and key sending live
// in the overlay and KeyInjector; this class lays out, hit tests and draws.

#include <cstdint>
#include <vector>

#include "keyboardlayout.h"
#include "uisurface.h"

namespace pd {

class KeyboardPanel {
public:
    static constexpr int kUnit = 112;   // pixels per key unit
    static constexpr int kMargin = 30;
    static constexpr int kWidth = kMargin * 2 + static_cast<int>(kKeyboardUnitsW) * kUnit;
    static constexpr int kHeight = kMargin * 2 + static_cast<int>(kKeyboardUnitsH) * kUnit;

    enum KeyFlags : uint8_t { kDown = 1, kLatched = 2, kHover = 4 };

    struct State {
        std::vector<uint8_t> keys;  // KeyFlags per key
        uintptr_t layout = 0;       // HKL used for the labels
        bool shift = false;
        bool caps = false;          // Caps Lock is on in Windows
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    int hitTest(float u, float v) const;

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_charFormat, m_wordFormat, m_iconFormat, m_smallIconFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
