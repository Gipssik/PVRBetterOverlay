#pragma once

// A short notice above the toolbar, for a few seconds after something didn't work: e.g. Windows blocking the
// overlay's mouse and keyboard while an administrator window is in front. Not interactive.

#include <string>

#include "uisurface.h"

namespace pd {

class NoticePanel {
public:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 170;

    struct State {
        std::wstring title, detail;
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_titleFormat, m_detailFormat, m_iconFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
