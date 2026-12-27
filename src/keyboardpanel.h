#pragma once

// The virtual keyboard that opens below the toolbar (Keyboard button). Character keys are labeled with
// what they type in the foreground window's Windows input language. Interaction and key sending live
// in the overlay and KeyInjector; this class lays out, hit tests and draws.

#include <cstdint>
#include <string>
#include <vector>

#include "keyboardlayout.h"
#include "swipedecoder.h"
#include "uisurface.h"

namespace pd {

class KeyboardPanel {
public:
    static constexpr int kUnit = 112;   // pixels per key unit
    static constexpr int kMargin = 30;
    static constexpr int kWidth = kMargin * 2 + static_cast<int>(kKeyboardUnitsW) * kUnit;
    static constexpr int kHeight = kMargin * 2 + static_cast<int>(kKeyboardUnitsH) * kUnit;

    enum KeyFlags : uint8_t { kDown = 1, kLatched = 2, kHover = 4 };

    static constexpr size_t kMaxChoices = 4;

    struct State {
        std::vector<uint8_t> keys;  // KeyFlags per key
        uintptr_t layout = 0;       // HKL used for the labels
        bool shift = false;
        bool caps = false;          // Caps Lock is on in Windows
        std::vector<SwipePoint> trails[2];  // swipes being drawn, per hand
        // Words to pick from, in place of F1 to F12 while there are any.
        std::vector<std::wstring> choices;
        int chosen = -1;       // the one that was typed
        int hoverChoice = -1;
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    int hitTest(float u, float v) const;
    // Which of `count` choices is at this point, or -1.
    static int choiceAt(float u, float v, size_t count);
    static SwipePoint keyPoint(float u, float v);  // in key units

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);
    void drawChoices(const State& s);
    void drawTrail(const std::vector<SwipePoint>& trail);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_charFormat, m_wordFormat, m_iconFormat, m_smallIconFormat;
    winrt::com_ptr<ID2D1StrokeStyle> m_trailStyle;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
