#include "windowsurface.h"

#include <dxgi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "log.h"

namespace pd {

namespace {
constexpr double kSettleSeconds = 0.3;  // a new window size must hold this long before the canvas follows
constexpr int kMaxSize = 8192;

int roundUp(int v, int step) { return (v + step - 1) / step * step; }
}  // namespace

void WindowSurface::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context,
                               ID2D1DeviceContext* d2d, bool srgb) {
    m_session = session;
    m_device = device;
    m_context = context;
    m_d2d = d2d;
    m_srgb = srgb;
}

void WindowSurface::shutdown() {
    m_buffers.clear();
    if (m_chain && m_session) pvr_destroyTextureSwapChain(m_session, m_chain);
    m_chain = nullptr;
    m_target = nullptr;
    m_canvasSrv = nullptr;
    m_canvas = nullptr;
    m_sourceBitmap = nullptr;
    m_source = nullptr;
    m_sourceW = m_sourceH = m_width = m_height = 0;
    m_hasImage = false;
}

bool WindowSurface::ensureSource(SIZE content) {
    const bool fits = content.cx <= m_sourceW && content.cy <= m_sourceH;
    const bool wasteful = static_cast<long long>(content.cx) * content.cy * 4 < static_cast<long long>(m_sourceW) * m_sourceH;
    if (m_source && fits && !wasteful) return true;
    m_sourceBitmap = nullptr;
    m_source = nullptr;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(std::min(roundUp(content.cx, 64), kMaxSize));
    td.Height = static_cast<UINT>(std::min(roundUp(content.cy, 64), kMaxSize));
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(m_device->CreateTexture2D(&td, nullptr, m_source.put()))) return false;
    winrt::com_ptr<IDXGISurface> surface = m_source.as<IDXGISurface>();
    // Alpha ignored: GDI windows leave it at zero, and the rounded corners come from our own mask.
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                               D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    if (FAILED(m_d2d->CreateBitmapFromDxgiSurface(surface.get(), &props, m_sourceBitmap.put()))) {
        m_source = nullptr;
        return false;
    }
    m_sourceW = static_cast<int>(td.Width);
    m_sourceH = static_cast<int>(td.Height);
    return true;
}

bool WindowSurface::ensureCanvas(SIZE content, double now) {
    if (m_canvas) {
        if (content.cx == m_width && content.cy == m_height) {
            m_pending = {};
            return true;
        }
        if (content.cx != m_pending.cx || content.cy != m_pending.cy) {
            m_pending = content;
            m_pendingSince = now;
            return true;  // keep drawing into the old size for now
        }
        if (now - m_pendingSince < kSettleSeconds) return true;
    }
    m_pending = {};
    const int w = std::clamp(static_cast<int>(content.cx), 16, kMaxSize);
    const int h = std::clamp(static_cast<int>(content.cy), 16, kMaxSize);

    winrt::com_ptr<ID3D11Texture2D> canvas;
    winrt::com_ptr<ID3D11ShaderResourceView> srv;
    winrt::com_ptr<ID2D1Bitmap1> target;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(m_device->CreateTexture2D(&td, nullptr, canvas.put())) ||
        FAILED(m_device->CreateShaderResourceView(canvas.get(), nullptr, srv.put()))) {
        return m_canvas != nullptr;
    }
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                               D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(m_d2d->CreateBitmapFromDxgiSurface(canvas.as<IDXGISurface>().get(), &props, target.put()))) {
        return m_canvas != nullptr;
    }

    pvrTextureSwapChain chain = nullptr;
    std::vector<winrt::com_ptr<ID3D11Texture2D>> buffers;
    if (m_session) {
        pvrTextureSwapChainDesc desc{};
        desc.Type = pvrTexture_2D;
        // Like the screens: desktop pixels are sRGB unless the user says otherwise.
        desc.Format = m_srgb ? PVR_FORMAT_B8G8R8A8_UNORM_SRGB : PVR_FORMAT_B8G8R8A8_UNORM;
        desc.ArraySize = 1;
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.SampleCount = 1;
        desc.StaticImage = pvrFalse;
        desc.MiscFlags = pvrTextureMisc_DX_Typeless;
        desc.BindFlags = pvrTextureBind_None;
        const pvrResult r = pvr_createTextureSwapChainDX(m_session, m_device, &desc, &chain);
        if (r != pvr_success) {
            LOG("windows: swapchain %dx%d failed (%d)", w, h, r);
            return m_canvas != nullptr;
        }
        int length = 0;
        pvr_getTextureSwapChainLength(m_session, chain, &length);
        for (int i = 0; i < length; ++i) {
            winrt::com_ptr<ID3D11Texture2D> tex;
            pvr_getTextureSwapChainBufferDX(m_session, chain, i, IID_PPV_ARGS(tex.put()));
            buffers.push_back(tex);
        }
    }

    m_buffers.clear();
    if (m_chain) pvr_destroyTextureSwapChain(m_session, m_chain);
    m_chain = chain;
    m_buffers = std::move(buffers);
    m_canvas = canvas;
    m_canvasSrv = srv;
    m_target = target;
    m_width = w;
    m_height = h;
    m_hasImage = false;
    return true;
}

bool WindowSurface::render(float opacity) {
    if (!m_target || !m_sourceBitmap || m_content.cx <= 0 || m_content.cy <= 0) return false;
    const float w = static_cast<float>(m_width), h = static_cast<float>(m_height);
    const bool exact = m_content.cx == m_width && m_content.cy == m_height;
    const float radius = m_cornerPx * w / static_cast<float>(m_content.cx);

    m_d2d->SetTarget(m_target.get());
    m_d2d->BeginDraw();
    m_d2d->SetTransform(D2D1::Matrix3x2F::Identity());
    m_d2d->Clear(D2D1::ColorF(0, 0, 0, 0));
    winrt::com_ptr<ID2D1RoundedRectangleGeometry> mask;
    if (radius >= 0.5f) {
        winrt::com_ptr<ID2D1Factory> factory;
        m_d2d->GetFactory(factory.put());
        factory->CreateRoundedRectangleGeometry({{0, 0, w, h}, radius, radius}, mask.put());
    }
    if (mask) {
        m_d2d->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), mask.get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE), nullptr);
    }
    const D2D1_RECT_F src{0, 0, static_cast<float>(m_content.cx), static_cast<float>(m_content.cy)};
    m_d2d->DrawBitmap(m_sourceBitmap.get(), D2D1::RectF(0, 0, w, h), std::clamp(opacity, 0.0f, 1.0f),
                      exact ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_INTERPOLATION_MODE_LINEAR, &src);
    if (m_paused) drawPausedLabel(w, h);
    if (mask) m_d2d->PopLayer();
    const HRESULT hr = m_d2d->EndDraw();
    m_d2d->SetTarget(nullptr);
    if (FAILED(hr)) return false;

    if (m_chain) {
        int index = 0;
        if (pvr_getTextureSwapChainCurrentIndex(m_session, m_chain, &index) != pvr_success || index < 0 ||
            index >= static_cast<int>(m_buffers.size())) {
            return false;
        }
        m_context->CopyResource(m_buffers[index].get(), m_canvas.get());
        if (pvr_commitTextureSwapChain(m_session, m_chain) != pvr_success) return false;
    }
    m_hasImage = true;
    m_mipDirty = true;
    return true;
}

// Over the last image: a dark veil, and a card with a pause sign and two lines, sized to the canvas (the
// window's pixels).
void WindowSurface::drawPausedLabel(float w, float h) {
    const float size = std::clamp(std::min(w, h) * 0.04f, 12.0f, 72.0f);
    if (!m_dwrite) {
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m_dwrite.put()));
    }
    if (m_dwrite && std::fabs(size - m_pausedFontSize) > 0.5f) {
        m_pausedFormat = nullptr;
        m_pausedDetailFormat = nullptr;
        m_pausedIconFormat = nullptr;
        auto make = [&](const wchar_t* family, DWRITE_FONT_WEIGHT weight, float px, winrt::com_ptr<IDWriteTextFormat>& out) {
            if (FAILED(m_dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, px,
                                                  L"en-us", out.put()))) {
                return;
            }
            out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        };
        make(L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, size, m_pausedFormat);
        make(L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL, size * 0.7f, m_pausedDetailFormat);
        make(L"Segoe Fluent Icons", DWRITE_FONT_WEIGHT_NORMAL, size * 1.3f, m_pausedIconFormat);
        m_pausedFontSize = size;
    }
    winrt::com_ptr<ID2D1SolidColorBrush> brush;
    if (FAILED(m_d2d->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.45f), brush.put()))) return;
    m_d2d->FillRectangle(D2D1::RectF(0, 0, w, h), brush.get());
    if (!m_pausedFormat || !m_pausedDetailFormat || !m_pausedIconFormat) return;

    const wchar_t* title = L"Minimized on the PC";
    const wchar_t* detail = L"Not updating until it's restored";
    const float cardW = std::min(w - size, size * 14.0f), cardH = size * 4.4f;
    const float cx = w / 2, cy = h / 2;
    const D2D1_RECT_F card = D2D1::RectF(cx - cardW / 2, cy - cardH / 2, cx + cardW / 2, cy + cardH / 2);
    brush->SetColor(D2D1::ColorF(0.07f, 0.08f, 0.11f, 1.0f));
    m_d2d->FillRoundedRectangle(D2D1::RoundedRect(card, size * 0.6f, size * 0.6f), brush.get());
    brush->SetColor(D2D1::ColorF(1, 1, 1, 0.92f));
    const float top = card.top + size * 0.35f;
    m_d2d->DrawText(L"\uE769", 1, m_pausedIconFormat.get(), D2D1::RectF(card.left, top, card.right, top + size * 1.5f), brush.get());  // Pause
    m_d2d->DrawText(title, static_cast<UINT32>(wcslen(title)), m_pausedFormat.get(),
                    D2D1::RectF(card.left, top + size * 1.55f, card.right, top + size * 2.75f), brush.get());
    brush->SetColor(D2D1::ColorF(0.75f, 0.78f, 0.85f, 1));
    m_d2d->DrawText(detail, static_cast<UINT32>(wcslen(detail)), m_pausedDetailFormat.get(),
                    D2D1::RectF(card.left, top + size * 2.75f, card.right, top + size * 3.7f), brush.get());
}

ID3D11ShaderResourceView* WindowSurface::updateMips() {
    if (!m_hasImage || !m_canvas) return nullptr;
    if (m_mipTex) {
        D3D11_TEXTURE2D_DESC d{};
        m_mipTex->GetDesc(&d);
        if (d.Width != static_cast<UINT>(m_width) || d.Height != static_cast<UINT>(m_height)) {
            m_mipTex = nullptr;
            m_mipSrv = nullptr;
        }
    }
    if (!m_mipTex) {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = static_cast<UINT>(m_width);
        td.Height = static_cast<UINT>(m_height);
        td.MipLevels = 0;  // full chain
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        if (FAILED(m_device->CreateTexture2D(&td, nullptr, m_mipTex.put())) ||
            FAILED(m_device->CreateShaderResourceView(m_mipTex.get(), nullptr, m_mipSrv.put()))) {
            LOG("windows: no mipmapped copy %dx%d for recording", m_width, m_height);
            m_mipTex = nullptr;
            m_mipSrv = nullptr;
            return nullptr;
        }
        m_mipDirty = true;
    }
    if (m_mipDirty) {
        m_context->CopySubresourceRegion(m_mipTex.get(), 0, 0, 0, 0, m_canvas.get(), 0, nullptr);
        m_context->GenerateMips(m_mipSrv.get());
        m_mipDirty = false;
    }
    return m_mipSrv.get();
}

bool WindowSurface::draw(ID3D11Texture2D* frame, SIZE content, float opacity, float cornerPx, double now) {
    if (!frame || !m_device) return false;
    D3D11_TEXTURE2D_DESC fd{};
    frame->GetDesc(&fd);
    // A window that just grew still comes in its old, smaller frames for a moment: use what's there.
    content.cx = std::min<LONG>(content.cx, static_cast<LONG>(fd.Width));
    content.cy = std::min<LONG>(content.cy, static_cast<LONG>(fd.Height));
    content.cx = std::min<LONG>(content.cx, kMaxSize);
    content.cy = std::min<LONG>(content.cy, kMaxSize);
    if (content.cx < 2 || content.cy < 2) return false;
    if (!ensureSource(content) || !ensureCanvas(content, now)) return false;
    const D3D11_BOX box{0, 0, 0, static_cast<UINT>(content.cx), static_cast<UINT>(content.cy), 1};
    m_context->CopySubresourceRegion(m_source.get(), 0, 0, 0, 0, frame, 0, &box);
    m_content = content;
    m_cornerPx = cornerPx;
    return render(opacity);
}

bool WindowSurface::redraw(float opacity, double now) {
    if (!m_sourceBitmap || m_content.cx <= 0) return false;
    if (!ensureCanvas(m_content, now)) return false;
    return render(opacity);
}

}  // namespace pd
