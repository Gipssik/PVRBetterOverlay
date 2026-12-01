#include "uisurface.h"

#include <dxgi.h>

#include "log.h"

namespace pd {

bool UiSurface::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context, int width,
                           int height) {
    m_session = session;
    m_context = context;
    m_width = width;
    m_height = height;

    if (session) {
        pvrTextureSwapChainDesc desc{};
        desc.Type = pvrTexture_2D;
        desc.Format = PVR_FORMAT_B8G8R8A8_UNORM_SRGB;  // UI colors are authored in sRGB
        desc.ArraySize = 1;
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.SampleCount = 1;
        desc.StaticImage = pvrFalse;
        desc.MiscFlags = pvrTextureMisc_DX_Typeless;
        desc.BindFlags = pvrTextureBind_None;
        const pvrResult r = pvr_createTextureSwapChainDX(session, device, &desc, &m_chain);
        if (r != pvr_success) {
            LOG("ui: swapchain creation failed (%d)", r);
            return false;
        }
        int length = 0;
        pvr_getTextureSwapChainLength(session, m_chain, &length);
        for (int i = 0; i < length; ++i) {
            winrt::com_ptr<ID3D11Texture2D> tex;
            pvr_getTextureSwapChainBufferDX(session, m_chain, i, IID_PPV_ARGS(tex.put()));
            m_buffers.push_back(tex);
        }
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    winrt::check_hresult(device->CreateTexture2D(&td, nullptr, m_canvas.put()));
    winrt::check_hresult(device->CreateShaderResourceView(m_canvas.get(), nullptr, m_srv.put()));

    D2D1_FACTORY_OPTIONS options{};
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory1), &options,
                                           m_d2dFactory.put_void()));
    winrt::com_ptr<IDXGIDevice> dxgi;
    winrt::check_hresult(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
    winrt::com_ptr<ID2D1Device> d2dDevice;
    winrt::check_hresult(m_d2dFactory->CreateDevice(dxgi.get(), d2dDevice.put()));
    winrt::check_hresult(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_d2d.put()));

    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                               D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    winrt::check_hresult(m_d2d->CreateBitmapFromDxgiSurface(m_canvas.as<IDXGISurface>().get(), &props, m_target.put()));
    m_d2d->SetTarget(m_target.get());
    m_d2d->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);  // ClearType needs an opaque target
    winrt::check_hresult(m_d2d->CreateSolidColorBrush(D2D1_COLOR_F{1, 1, 1, 1}, m_brush.put()));

    winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                             reinterpret_cast<IUnknown**>(m_dwrite.put())));
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(m_wic.put())));
    return true;
}

void UiSurface::shutdown() {
    m_buffers.clear();
    if (m_chain) pvr_destroyTextureSwapChain(m_session, m_chain);
    m_chain = nullptr;
}

void UiSurface::beginDraw() {
    m_d2d->BeginDraw();
    m_d2d->SetTransform(D2D1::Matrix3x2F::Identity());
    m_d2d->Clear(D2D1_COLOR_F{0, 0, 0, 0});
}

bool UiSurface::endDraw() {
    const HRESULT hr = m_d2d->EndDraw();
    if (FAILED(hr)) {
        LOG("ui: EndDraw failed 0x%08lx", hr);
        return false;
    }
    if (!m_chain) return true;
    int index = 0;
    if (pvr_getTextureSwapChainCurrentIndex(m_session, m_chain, &index) != pvr_success || index < 0 ||
        index >= static_cast<int>(m_buffers.size())) {
        return false;
    }
    m_context->CopyResource(m_buffers[index].get(), m_canvas.get());
    pvr_commitTextureSwapChain(m_session, m_chain);
    return true;
}

winrt::com_ptr<IDWriteTextFormat> UiSurface::makeTextFormat(float size, DWRITE_FONT_WEIGHT weight,
                                                           DWRITE_TEXT_ALIGNMENT align, const wchar_t* family) const {
    winrt::com_ptr<IDWriteTextFormat> format;
    winrt::check_hresult(m_dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                    DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", format.put()));
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetTextAlignment(align);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return format;
}

}  // namespace pd
