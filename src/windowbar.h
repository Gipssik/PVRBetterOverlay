#pragma once

// The bar under a window in VR, shown while you point at the window:
//   [ ⠿  Window title ........ ]  [Pin]  [Settings]  [Remove]
// Holding the trigger on the title part moves the window. Pin keeps it over games; Settings opens its page in
// the Windows sheet; Remove takes it out of VR (the app keeps running). While the window is minimized on the
// PC (it can't update then), a Restore button comes first: it un-minimizes it without taking the focus. Like the other panels, this class only
// lays out, hit tests and draws; the window host decides what happens.

#include <string>

#include "uisurface.h"

namespace pd {

enum class BarElement { None, Grab, Restore, Pin, Settings, Remove };

class WindowBar {
public:
    static constexpr int kWidth = 1000;
    static constexpr int kHeight = 110;

    struct State {
        std::wstring title;
        bool pinned = false;
        bool minimized = false;
        bool grabbed = false;
        BarElement hover = BarElement::None;
        BarElement pressed = BarElement::None;
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    static BarElement hitTest(float u, float v, bool minimized);
    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);
    void drawButton(BarElement e, const State& s, const wchar_t* icon, bool on, bool danger);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_titleFormat, m_iconFormat, m_gripFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
