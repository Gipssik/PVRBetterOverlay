#pragma once

// Per-monitor desktop capture via Windows.Graphics.Capture. Unlike DXGI Desktop Duplication it
// works across GPUs, includes the mouse cursor and copes with mixed DPI, which is exactly what a
// multi-monitor setup needs.

#include <windows.h>
#include <d3d11_4.h>

#include <string>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include "layout.h"

namespace pd {

struct MonitorInfo {
    HMONITOR handle = nullptr;
    MonitorRect rect;
    std::wstring device;  // e.g. \\.\DISPLAY1
};

// Sorted left-to-right, top-to-bottom so the order is stable between calls.
std::vector<MonitorInfo> enumerateMonitors();

winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice makeWinrtDevice(ID3D11Device* device);

class MonitorCapture {
public:
    MonitorCapture(const winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice& device, const MonitorInfo& monitor);
    ~MonitorCapture();
    MonitorCapture(const MonitorCapture&) = delete;
    MonitorCapture& operator=(const MonitorCapture&) = delete;

    // Drain the frame pool, keeping only the newest frame. Call every frame, even while hidden,
    // so a frame is never left stale in the pool.
    void poll();

    // If poll() found a new frame since the last call, return its texture and content size.
    // The texture stays valid until the next poll().
    bool takeFresh(winrt::com_ptr<ID3D11Texture2D>& texture, SIZE& contentSize);

private:
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice m_device;
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem m_item{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool m_pool{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession m_session{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame m_held{nullptr};
    winrt::Windows::Graphics::SizeInt32 m_poolSize{};
    bool m_fresh = false;
    std::wstring m_name;
};

}  // namespace pd
