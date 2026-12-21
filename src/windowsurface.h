#pragma once

// The image of one desktop window for a quad layer. Each captured frame is drawn with Direct2D into a canvas
// with rounded corners (the window's own, which the capture fills with junk) and the window's opacity, then
// copied into a PVR swapchain. The capture's alpha is ignored: windows drawn with GDI leave it at zero.
//
// Windows change size (sometimes every frame while being resized), and swapchains are slow to remake. So
// the canvas keeps its size until the window's has been steady for a moment; meanwhile the frames are scaled
// into it.
//
// A minimized window can't be captured (Windows doesn't draw it), so its last image stays; "paused" dims it and
// says so.

#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite.h>

#include <vector>

#include <winrt/base.h>

#include "PVR_API.h"
#include "PVR_API_D3D.h"

namespace pd {

class WindowSurface {
public:
    WindowSurface() = default;
    ~WindowSurface() { shutdown(); }
    WindowSurface(const WindowSurface&) = delete;
    WindowSurface& operator=(const WindowSurface&) = delete;

    // `d2d` is shared by every window (it must belong to `device`). With a null session there is no swapchain
    // (previews and tests); the canvas still works.
    void initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context, ID2D1DeviceContext* d2d,
                    bool srgb);
    void shutdown();

    // Draws a captured frame (`content` pixels at its top left). `cornerPx` is the rounding radius in frame
    // pixels. Returns false if nothing could be drawn.
    bool draw(ID3D11Texture2D* frame, SIZE content, float opacity, float cornerPx, double now);
    // Draws the last frame again (opacity changed). False if there is none.
    bool redraw(float opacity, double now);

    bool hasImage() const { return m_hasImage; }
    // Dim the image and say the window is minimized on the PC (call redraw() after a change).
    void setPaused(bool paused) { m_paused = paused; }
    bool paused() const { return m_paused; }
    pvrTextureSwapChain chain() const { return m_chain; }
    ID3D11ShaderResourceView* srv() const { return m_canvasSrv.get(); }
    ID3D11Texture2D* canvas() const { return m_canvas.get(); }
    int width() const { return m_width; }    // canvas pixels
    int height() const { return m_height; }
    SIZE content() const { return m_content; }  // the last frame's size: the window's real aspect
    // A new size is waiting to settle: call redraw() now and then, a still window sends no frames.
    bool settling() const { return m_pending.cx != 0; }
    // For drawing it into an eye buffer (recording): a copy of the canvas with mipmaps, brought up to date.
    // A big window is drawn much smaller than its pixels there, and without them its text would shimmer.
    ID3D11ShaderResourceView* updateMips();
    ID3D11ShaderResourceView* mipSrv() const { return m_mipSrv.get(); }

private:
    bool ensureSource(SIZE content);
    bool ensureCanvas(SIZE content, double now);
    bool render(float opacity);
    void drawPausedLabel(float w, float h);

    pvrSessionHandle m_session = nullptr;
    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    ID2D1DeviceContext* m_d2d = nullptr;
    bool m_srgb = true;

    // The frame, copied out of the capture's pool (with room to grow).
    winrt::com_ptr<ID3D11Texture2D> m_source;
    winrt::com_ptr<ID2D1Bitmap1> m_sourceBitmap;
    int m_sourceW = 0, m_sourceH = 0;
    SIZE m_content{};
    float m_cornerPx = 0;

    winrt::com_ptr<ID3D11Texture2D> m_canvas;
    winrt::com_ptr<ID3D11ShaderResourceView> m_canvasSrv;
    winrt::com_ptr<ID2D1Bitmap1> m_target;
    pvrTextureSwapChain m_chain = nullptr;
    std::vector<winrt::com_ptr<ID3D11Texture2D>> m_buffers;
    int m_width = 0, m_height = 0;
    SIZE m_pending{};  // a new size waiting to settle
    double m_pendingSince = 0;
    bool m_hasImage = false;
    bool m_paused = false;
    winrt::com_ptr<IDWriteFactory> m_dwrite;
    winrt::com_ptr<IDWriteTextFormat> m_pausedFormat, m_pausedDetailFormat, m_pausedIconFormat;
    float m_pausedFontSize = 0;

    winrt::com_ptr<ID3D11Texture2D> m_mipTex;
    winrt::com_ptr<ID3D11ShaderResourceView> m_mipSrv;
    bool m_mipDirty = true;
};

}  // namespace pd
