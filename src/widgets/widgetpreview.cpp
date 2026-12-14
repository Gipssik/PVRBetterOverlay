// --preview-widgets <dir>: every built-in widget with demo data, once per theme (panel and transparent), over a busy
// background (bright and dark areas) so readability and the soft edges can be judged without a headset.

#include <d3d11.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include "diagnostics.h"
#include "log.h"
#include "sim/simdemo.h"
#include "texutil.h"
#include "uisurface.h"
#include "pvrbo_plugin.h"
#include "widgets/pluginhost.h"
#include "widgets/presets.h"
#include "widgets/widget.h"

namespace pd {

int runWidgetPreview(const std::wstring& outDir) {
    using namespace widgets;
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                           nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, ctx.put()));
    sim::Snapshot snap;
    sim::Derived derived;
    sys::Snapshot system;

    // Every widget with its default options, plus the variants of Inputs, CPU and Clock.
    auto list = makeRacingWidgets();
    for (auto& w : makeSystemWidgets()) list.push_back(std::move(w));
    struct Item {
        size_t widget;
        std::vector<int> options;
        std::unique_ptr<UiSurface> surface;
        float x = 0, y = 0;
    };
    std::vector<Item> items;
    for (size_t i = 0; i < list.size(); ++i) {
        items.push_back({i, defaultOptions(list[i]->info()), nullptr});
        if (list[i]->info().id == "inputs") {
            items.push_back({i, {1, 1, 0}, nullptr});  // graph + wheel
            items.push_back({i, {0, 1, 1}, nullptr});  // bars + wheel, no clutch
            items.push_back({i, {1, 0, 0}, nullptr});  // graph + bar
        }
        if (list[i]->info().id == "cpu") items.push_back({i, {1}, nullptr});         // every thread
        if (list[i]->info().id == "clock") items.push_back({i, {1, 1, 1}, nullptr});  // 12 h, seconds, date
    }
    // Each theme with a panel and transparent; widget sizes follow the theme, so the shelves are laid out each time.
    for (int variant = 0; variant < kStyleCount * 2; ++variant) {
        const Style style = static_cast<Style>(variant / 2);
        const bool transparent = variant % 2 == 1;
        // Shelves on the sheet, drawn at half size.
        constexpr int kSheetW = 2200;
        float x = 30, y = 30, rowH = 0;
        for (auto& it : items) {
            int w = 0, h = 0;
            list[it.widget]->canvasSize(it.options, style, w, h);
            it.surface = std::make_unique<UiSurface>();
            if (!it.surface->initialize(nullptr, device.get(), ctx.get(), w, h)) return 1;
            if (x + w * 0.5f > kSheetW - 30) {
                x = 30;
                y += rowH + 30;
                rowH = 0;
            }
            it.x = x;
            it.y = y;
            x += w * 0.5f + 30;
            rowH = std::max(rowH, h * 0.5f);
        }
        const int kSheetH = static_cast<int>(y + rowH + 30);
        UiSurface sheet;
        if (!sheet.initialize(nullptr, device.get(), ctx.get(), kSheetW, kSheetH)) return 1;

        for (auto& it : items) {
            Canvas cv(*it.surface);
            // A few seconds of frames first, so traces and smoothing have a history.
            for (double t = 7.0; t <= 12.0001; t += 1.0 / 30) {
                sim::makeDemo(t, snap, derived);
                sys::makeDemo(t, system);
                const DrawContext dc{snap, derived, it.options, t, &system};
                cv.begin(style, transparent, 1.0f);
                list[it.widget]->draw(cv, dc);
                cv.end();
            }
        }
        auto* d2d = sheet.d2d();
        sheet.beginDraw();
        // Background: a dusky sky with a bright band and a dark cockpit-like lower part.
        auto* brush = sheet.brush();
        for (int yy = 0; yy < kSheetH; yy += 4) {
            const float t = static_cast<float>(yy) / kSheetH;
            brush->SetColor({0.35f + 0.4f * (1 - t), 0.42f + 0.35f * (1 - t), 0.55f + 0.3f * (1 - t), 1});
            d2d->FillRectangle({0, static_cast<float>(yy), kSheetW, static_cast<float>(yy + 4)}, brush);
        }
        brush->SetColor({0.92f, 0.93f, 0.95f, 1});
        d2d->FillRectangle({0, kSheetH * 0.33f, kSheetW, kSheetH * 0.43f}, brush);  // bright: sky near the horizon
        brush->SetColor({0.07f, 0.07f, 0.08f, 1});
        d2d->FillRectangle({0, kSheetH * 0.7f, kSheetW, static_cast<float>(kSheetH)}, brush);  // dark: dashboard
        for (auto& it : items) {
            winrt::com_ptr<ID2D1Bitmap1> bmp;
            const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                                       D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            winrt::com_ptr<IDXGISurface> dxgi;
            winrt::check_hresult(it.surface->canvas()->QueryInterface(IID_PPV_ARGS(dxgi.put())));
            winrt::check_hresult(d2d->CreateBitmapFromDxgiSurface(dxgi.get(), &props, bmp.put()));
            const float w = it.surface->width() * 0.5f, h = it.surface->height() * 0.5f;
            d2d->DrawBitmap(bmp.get(), {it.x, it.y, it.x + w, it.y + h}, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        }
        sheet.endDraw();
        const std::wstring path =
            outDir + L"\\widgets_" + styleName(style) + (transparent ? L"_transparent" : L"") + L".bmp";
        if (!saveTextureBmp(device.get(), ctx.get(), sheet.canvas(), {kSheetW, kSheetH}, path)) return 1;
        LOG("preview: %ls", path.c_str());
    }
    return 0;
}

// --test-plugin <plugin folder> <dir>: starts the plugin the way the overlay does, waits up to 15 s for a frame
// of each of its widgets and saves them to <dir>\\plugin_<widget>.bmp. For plugin authors: no headset needed.
int runPluginTest(const std::wstring& folder, const std::wstring& outDir) {
    using namespace widgets;
    PluginManifest manifest;
    std::wstring error;
    if (!parseManifest(readTextFile(folder + L"\\plugin.json"), manifest, error)) {
        LOG("test-plugin: %ls", error.c_str());
        fwprintf(stderr, L"%ls\n", error.c_str());
        return 1;
    }
    std::wstring parent = folder;
    while (!parent.empty() && (parent.back() == L'\\' || parent.back() == L'/')) parent.pop_back();
    parent = parent.substr(0, parent.find_last_of(L"\\/"));
    PluginHost host;
    host.scan(parent);
    if (!host.find(manifest.id)) {
        fwprintf(stderr, L"plugin %hs not found next to its siblings in %ls\n", manifest.id.c_str(), parent.c_str());
        return 1;
    }
    host.setEnabled(manifest.id, true);
    for (const auto& w : manifest.widgets) host.setFlags(manifest.id, w.id, PVRBO_SHOWN | PVRBO_EDITING);

    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                           nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, ctx.put()));
    std::vector<bool> done(manifest.widgets.size(), false);
    size_t remaining = done.size();
    const auto start = std::chrono::steady_clock::now();
    while (remaining > 0 && std::chrono::steady_clock::now() - start < std::chrono::seconds(15)) {
        host.tick(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        for (size_t i = 0; i < manifest.widgets.size(); ++i) {
            if (done[i]) continue;
            const auto& w = manifest.widgets[i];
            uint32_t seq = 0;
            std::vector<uint8_t> pixels;
            if (!host.takeFrame(manifest.id, w.id, seq, pixels)) continue;
            // Over a mid grey, so both light and dark parts and the transparency show.
            UiSurface surface;
            if (!surface.initialize(nullptr, device.get(), ctx.get(), w.width, w.height)) return 1;
            surface.beginDraw();
            surface.d2d()->Clear({0.45f, 0.48f, 0.52f, 1});
            winrt::com_ptr<ID2D1Bitmap1> bmp;
            const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                                       D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            surface.d2d()->CreateBitmap({static_cast<UINT32>(w.width), static_cast<UINT32>(w.height)}, pixels.data(),
                                        static_cast<UINT32>(w.width) * 4, &props, bmp.put());
            if (bmp) surface.d2d()->DrawBitmap(bmp.get());
            surface.endDraw();
            const std::wstring path = outDir + L"\\plugin_" + fromUtf8(w.id) + L".bmp";
            saveTextureBmp(device.get(), ctx.get(), surface.canvas(), {w.width, w.height}, path);
            wprintf(L"%hs/%hs: frame %u -> %ls\n", manifest.id.c_str(), w.id.c_str(), seq, path.c_str());
            done[i] = true;
            --remaining;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    const std::wstring status = host.statusText(manifest.id);
    host.setEnabled(manifest.id, false);
    if (remaining > 0) {
        fwprintf(stderr, L"no frame from %zu widget(s) within 15 s (plugin: %ls)\n", remaining, status.c_str());
        return 1;
    }
    return 0;
}

// --install-plugin <zip or folder>: what Plugins > Import does, from a command line.
int runInstallPlugin(const std::wstring& source) {
    widgets::PluginHost host;
    std::wstring error;
    const std::string id = host.install(source, appDataDir() + L"\\plugins", error);
    if (id.empty()) {
        LOG("install-plugin: %ls", error.c_str());
        fwprintf(stderr, L"%ls\n", error.c_str());
        return 1;
    }
    wprintf(L"Installed %hs. Switch it on in the overlay: Plugins on the toolbar.\n", id.c_str());
    return 0;
}

}  // namespace pd
