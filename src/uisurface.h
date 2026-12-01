#pragma once

// A 2D UI surface for a quad layer: Direct2D/DirectWrite draw into a canvas texture, which is then copied
// into a PVR swapchain and committed. Shared by the toolbar and the games panel.

#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite.h>
#include <wincodec.h>

#include <vector>

#include <winrt/base.h>

#include "PVR_API.h"
#include "PVR_API_D3D.h"

namespace pd {

class UiSurface {
public:
    // With a null session only the canvas is created (for previews without a headset).
    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context, int width, int height);
    void shutdown();

    ID2D1DeviceContext* d2d() const { return m_d2d.get(); }
    ID2D1SolidColorBrush* brush() const { return m_brush.get(); }
    IDWriteFactory* dwrite() const { return m_dwrite.get(); }
    IWICImagingFactory* wic() const { return m_wic.get(); }
    ID3D11Texture2D* canvas() const { return m_canvas.get(); }
    ID3D11ShaderResourceView* srv() const { return m_srv.get(); }  // the canvas, for drawing it in 3D
    pvrTextureSwapChain chain() const { return m_chain; }
    int width() const { return m_width; }
    int height() const { return m_height; }

    void beginDraw();
    // Ends drawing and, with a swapchain, copies the canvas into it and commits. Returns false on failure.
    bool endDraw();

    winrt::com_ptr<IDWriteTextFormat> makeTextFormat(float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                                                     const wchar_t* family = L"Segoe UI") const;
    // Windows 11's icon font; glyphs are Private Use Area code points (e.g. U+E713 Settings).
    winrt::com_ptr<IDWriteTextFormat> makeIconFormat(float size) const {
        return makeTextFormat(size, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, L"Segoe Fluent Icons");
    }

private:
    pvrSessionHandle m_session = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    int m_width = 0, m_height = 0;
    pvrTextureSwapChain m_chain = nullptr;
    std::vector<winrt::com_ptr<ID3D11Texture2D>> m_buffers;
    winrt::com_ptr<ID3D11Texture2D> m_canvas;
    winrt::com_ptr<ID3D11ShaderResourceView> m_srv;

    winrt::com_ptr<ID2D1Factory1> m_d2dFactory;
    winrt::com_ptr<ID2D1DeviceContext> m_d2d;
    winrt::com_ptr<ID2D1Bitmap1> m_target;
    winrt::com_ptr<ID2D1SolidColorBrush> m_brush;
    winrt::com_ptr<IDWriteFactory> m_dwrite;
    winrt::com_ptr<IWICImagingFactory> m_wic;
};

}  // namespace pd
