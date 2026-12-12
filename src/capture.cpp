#include "capture.h"

#include <dxgi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <algorithm>

#include "log.h"

namespace pd {

using namespace winrt::Windows::Graphics::Capture;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;

namespace {
constexpr int kPoolBuffers = 3;  // one held by us, the rest for new frames
constexpr auto kPixelFormat = DirectXPixelFormat::B8G8R8A8UIntNormalized;

BOOL CALLBACK collectMonitor(HMONITOR handle, HDC, LPRECT, LPARAM user) {
    auto* list = reinterpret_cast<std::vector<MonitorInfo>*>(user);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoW(handle, &mi)) {
        MonitorInfo info;
        info.handle = handle;
        info.rect = {mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom,
                     (mi.dwFlags & MONITORINFOF_PRIMARY) != 0};
        info.device = mi.szDevice;
        list->push_back(info);
    }
    return TRUE;
}
}  // namespace

std::vector<MonitorInfo> enumerateMonitors() {
    std::vector<MonitorInfo> list;
    EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&list));
    std::sort(list.begin(), list.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
        return a.rect.left != b.rect.left ? a.rect.left < b.rect.left : a.rect.top < b.rect.top;
    });
    return list;
}

IDirect3DDevice makeWinrtDevice(ID3D11Device* device) {
    winrt::com_ptr<IDXGIDevice> dxgi;
    winrt::check_hresult(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
    winrt::com_ptr<::IInspectable> inspectable;
    winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
    return inspectable.as<IDirect3DDevice>();
}

GraphicsCapture::GraphicsCapture(const IDirect3DDevice& device, const MonitorInfo& monitor)
    : m_device(device), m_name(monitor.device) {
    auto interop = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    winrt::check_hresult(interop->CreateForMonitor(monitor.handle, winrt::guid_of<IGraphicsCaptureItem>(),
                                                   winrt::put_abi(m_item)));
    start();
}

GraphicsCapture::GraphicsCapture(const IDirect3DDevice& device, HWND window, const std::wstring& name)
    : m_device(device), m_name(name) {
    auto interop = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    winrt::check_hresult(interop->CreateForWindow(window, winrt::guid_of<IGraphicsCaptureItem>(), winrt::put_abi(m_item)));
    start();
}

void GraphicsCapture::start() {
    m_poolSize = m_item.Size();
    m_pool = Direct3D11CaptureFramePool::CreateFreeThreaded(m_device, kPixelFormat, kPoolBuffers, m_poolSize);
    m_session = m_pool.CreateCaptureSession(m_item);
    m_session.IsCursorCaptureEnabled(true);
    try {
        m_session.IsBorderRequired(false);  // no yellow capture border (Windows 11)
    } catch (const winrt::hresult_error&) {
        LOG("capture %ls: could not disable capture border", m_name.c_str());
    }
    m_session.StartCapture();
    LOG("capture %ls: started %dx%d", m_name.c_str(), m_poolSize.Width, m_poolSize.Height);
}

GraphicsCapture::~GraphicsCapture() {
    if (m_held) m_held.Close();
    if (m_session) m_session.Close();
    if (m_pool) m_pool.Close();
}

void GraphicsCapture::poll() {
    Direct3D11CaptureFrame newest{nullptr};
    while (auto frame = m_pool.TryGetNextFrame()) {
        if (newest) newest.Close();
        newest = frame;
    }
    if (!newest) {
        return;
    }
    if (m_held) m_held.Close();
    m_held = newest;
    m_fresh = true;

    const auto content = m_held.ContentSize();
    if (content.Width != m_poolSize.Width || content.Height != m_poolSize.Height) {
        // Monitor resolution or window size changed; the next frames will come at the new size.
        LOG("capture %ls: size %dx%d -> %dx%d", m_name.c_str(), m_poolSize.Width, m_poolSize.Height, content.Width,
            content.Height);
        m_poolSize = content;
        m_pool.Recreate(m_device, kPixelFormat, kPoolBuffers, m_poolSize);
    }
}

bool GraphicsCapture::takeFresh(winrt::com_ptr<ID3D11Texture2D>& texture, SIZE& contentSize) {
    if (!m_fresh || !m_held) {
        return false;
    }
    m_fresh = false;
    auto access = m_held.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    texture = nullptr;
    winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(texture.put())));
    const auto content = m_held.ContentSize();
    contentSize = {content.Width, content.Height};
    return true;
}

}  // namespace pd
