#include "diagnostics.h"

#include <d3d11.h>

#include <d3dcompiler.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

#include "PVR_API.h"
#include "capture.h"
#include "eyelayer.h"
#include "games.h"
#include "gamespanel.h"
#include "keyboardpanel.h"
#include "models.h"
#include "audio.h"
#include "panel.h"
#include "pickerpanel.h"
#include "pimaxcapture.h"
#include "pimaxconfig.h"
#include "quality.h"
#include "settingspanel.h"
#include "system/batteryreader.h"
#include "system/hwmonitor.h"
#include "sim/simdemo.h"
#include "widgets/widgethost.h"
#include "widgets/widgetspanel.h"
#include "noticepanel.h"
#include "hudpanel.h"
#include "inputwatcher.h"
#include "windowbar.h"
#include "windowlist.h"
#include "windowspanel.h"
#include "windowsurface.h"
#include "shaders.h"
#include "texutil.h"
#include "log.h"
#include "settings.h"

namespace pd {


int runCaptureTest(const std::wstring& outDir) {
    LOG("capture test -> %ls", outDir.c_str());
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                           nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, ctx.put()));
    device.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
    auto winrtDevice = makeWinrtDevice(device.get());

    const auto monitors = enumerateMonitors();
    const Settings settings = Settings::load(appDataDir() + L"\\settings.ini");
    std::vector<MonitorRect> rects;
    for (const auto& m : monitors) rects.push_back(m.rect);
    const auto layout = computeLayout(rects, settings.layout);

    int saved = 0;
    for (size_t i = 0; i < monitors.size(); ++i) {
        const auto& m = monitors[i];
        const auto& q = layout[i];
        LOG("monitor %zu %ls %ldx%ld at (%ld,%ld)%s -> quad %.2fx%.2fm at (%.2f, %.2f, %.2f) yaw %.1f deg", i,
            m.device.c_str(), m.rect.width(), m.rect.height(), m.rect.left, m.rect.top, m.rect.primary ? " primary" : "",
            q.widthM, q.heightM, q.pose.position.x, q.pose.position.y, q.pose.position.z,
            yawOf(q.pose.orientation) * 180.0f / kPi);

        GraphicsCapture capture(winrtDevice, m);
        winrt::com_ptr<ID3D11Texture2D> tex;
        SIZE size{};
        bool got = false;
        for (int tries = 0; tries < 100 && !got; ++tries) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            capture.poll();
            got = capture.takeFresh(tex, size);
        }
        if (!got) {
            LOG("  no frame within 2s");
            continue;
        }
        const std::wstring path = outDir + L"\\monitor_" + std::to_wstring(i) + L".bmp";
        if (saveTextureBmp(device.get(), ctx.get(), tex.get(), size, path)) {
            LOG("  saved %ldx%ld -> %ls", size.cx, size.cy, path.c_str());
            ++saved;
        }
    }
    LOG("capture test done: %d/%zu monitors", saved, monitors.size());
    return saved == static_cast<int>(monitors.size()) ? 0 : 1;
}

int runWindowsTest(const std::wstring& outDir, const std::wstring& only) {
    LOG("windows test -> %ls", outDir.c_str());
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                           nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, ctx.put()));
    device.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
    auto winrtDevice = makeWinrtDevice(device.get());
    winrt::com_ptr<ID2D1Factory1> factory;
    D2D1_FACTORY_OPTIONS options{};
    winrt::check_hresult(
        D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory1), &options, factory.put_void()));
    winrt::com_ptr<ID2D1Device> d2dDevice;
    winrt::check_hresult(factory->CreateDevice(device.as<IDXGIDevice>().get(), d2dDevice.put()));
    winrt::com_ptr<ID2D1DeviceContext> d2d;
    winrt::check_hresult(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2d.put()));

    const auto windows = listDesktopWindows();
    int saved = 0, tried = 0;
    for (const auto& w : windows) {
        RECT r{};
        windowFrame(w.hwnd, r);
        LOG("window \"%ls\" exe %ls class %ls %ldx%ld at (%ld,%ld)%s%s%s", w.title.c_str(), w.exe.c_str(), w.cls.c_str(),
            r.right - r.left, r.bottom - r.top, r.left, r.top, w.minimized ? " minimized" : "", w.panel ? " panel" : "",
            inputBlockedBy(w.hwnd) ? " administrator (blocks our input)" : "");
        if (w.minimized || tried >= 3) continue;
        if (!only.empty() && w.title.find(only) == std::wstring::npos) continue;
        ++tried;
        try {
            GraphicsCapture capture(winrtDevice, w.hwnd, w.title);
            winrt::com_ptr<ID3D11Texture2D> tex;
            SIZE size{};
            bool got = false;
            for (int tries = 0; tries < 100 && !got; ++tries) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                capture.poll();
                got = capture.takeFresh(tex, size);
            }
            if (!got) {
                LOG("  no frame within 2s");
                continue;
            }
            WindowSurface surface;
            surface.initialize(nullptr, device.get(), ctx.get(), d2d.get(), true);
            const float corner = 8.0f * GetDpiForWindow(w.hwnd) / 96.0f;
            if (!surface.draw(tex.get(), size, saved == 0 ? 0.5f : 1.0f, corner, 0)) {
                LOG("  drawing failed");
                continue;
            }
            const std::wstring path = outDir + L"\\window_" + std::to_wstring(saved) + L".bmp";
            if (saveTextureBmp(device.get(), ctx.get(), surface.canvas(), {surface.width(), surface.height()}, path)) {
                LOG("  saved %ldx%ld -> %ls", size.cx, size.cy, path.c_str());
                ++saved;
                // As it looks while minimized on the PC.
                surface.setPaused(true);
                if (surface.redraw(1.0f, 0)) {
                    saveTextureBmp(device.get(), ctx.get(), surface.canvas(), {surface.width(), surface.height()},
                                   outDir + L"\\window_" + std::to_wstring(saved - 1) + L"_minimized.bmp");
                }
                surface.setPaused(false);
                surface.redraw(saved == 1 ? 0.5f : 1.0f, 0);
                // The mipmapped copy drawn into recordings: save level 2 (a quarter of the size).
                if (ID3D11ShaderResourceView* mips = surface.updateMips()) {
                    winrt::com_ptr<ID3D11Resource> res;
                    mips->GetResource(res.put());
                    const UINT mw = std::max(1, surface.width() >> 2), mh = std::max(1, surface.height() >> 2);
                    D3D11_TEXTURE2D_DESC td{};
                    td.Width = mw;
                    td.Height = mh;
                    td.MipLevels = td.ArraySize = 1;
                    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                    td.SampleDesc.Count = 1;
                    winrt::com_ptr<ID3D11Texture2D> level;
                    if (SUCCEEDED(device->CreateTexture2D(&td, nullptr, level.put()))) {
                        ctx->CopySubresourceRegion(level.get(), 0, 0, 0, 0, res.get(), 2, nullptr);
                        const std::wstring mipPath = outDir + L"\\window_" + std::to_wstring(saved - 1) + L"_mip2.bmp";
                        saveTextureBmp(device.get(), ctx.get(), level.get(), {static_cast<LONG>(mw), static_cast<LONG>(mh)}, mipPath);
                    }
                } else {
                    LOG("  no mipmapped copy");
                }
            }
        } catch (const winrt::hresult_error& e) {
            LOG("  capture failed 0x%08lx: %ls", static_cast<unsigned long>(e.code()), e.message().c_str());
        }
    }
    LOG("windows test done: %zu windows, %d saved", windows.size(), saved);
    return saved == tried ? 0 : 1;
}

int runEnvironmentPreview(const std::wstring& outDir) {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                           D3D11_SDK_VERSION, device.put(), nullptr, ctx.put()));

    auto compileStage = [&](const char* entry, const char* target) {
        winrt::com_ptr<ID3DBlob> code, errors;
        if (FAILED(D3DCompile(shaders::kEnvironment, sizeof shaders::kEnvironment - 1, "environment", nullptr, nullptr,
                              entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.put(), errors.put()))) {
            LOG("preview: shader %s failed: %s", entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
        }
        return code;
    };
    auto vsCode = compileStage("vs", "vs_5_0");
    auto psCode = compileStage("ps", "ps_5_0");
    if (!vsCode || !psCode) return 1;
    winrt::com_ptr<ID3D11VertexShader> vs;
    winrt::com_ptr<ID3D11PixelShader> ps;
    winrt::check_hresult(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, vs.put()));
    winrt::check_hresult(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, ps.put()));

    constexpr int kW = 1600, kH = 1000;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = kW;
    td.Height = kH;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    winrt::com_ptr<ID3D11Texture2D> target;
    winrt::com_ptr<ID3D11RenderTargetView> rtv;
    winrt::check_hresult(device->CreateTexture2D(&td, nullptr, target.put()));
    winrt::check_hresult(device->CreateRenderTargetView(target.get(), nullptr, rtv.put()));

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(EnvConstants);
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    winrt::com_ptr<ID3D11Buffer> cb;
    winrt::check_hresult(device->CreateBuffer(&cbd, nullptr, cb.put()));

    // Wide 16:10 view from the origin, screens facing -Z.
    const pvrFovPort fov{0.75f, 0.75f, 1.2f, 1.2f};  // up, down, left, right tangents
    const EnvironmentParams params{{}, 0.0f};
    const std::pair<const wchar_t*, Pose> views[] = {
        {L"env_forward", {quatFromAxisAngle({1, 0, 0}, degToRad(-8))}},
        {L"env_left", {quatFromYaw(degToRad(70)) * quatFromAxisAngle({1, 0, 0}, degToRad(-5))}},
        {L"env_down", {quatFromAxisAngle({1, 0, 0}, degToRad(-50))}},
        {L"env_up", {quatFromYaw(degToRad(-30)) * quatFromAxisAngle({1, 0, 0}, degToRad(35))}},
    };
    for (const auto& [name, eye] : views) {
        const EnvConstants c = makeEnvConstants(eye, fov, params, kW, kH);
        ctx->UpdateSubresource(cb.get(), 0, nullptr, &c, 0, 0);
        ID3D11RenderTargetView* rt = rtv.get();
        ID3D11Buffer* cbs = cb.get();
        ctx->OMSetRenderTargets(1, &rt, nullptr);
        const D3D11_VIEWPORT vp{0, 0, kW, kH, 0, 1};
        ctx->RSSetViewports(1, &vp);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.get(), nullptr, 0);
        ctx->PSSetShader(ps.get(), nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, &cbs);
        ctx->Draw(3, 0);
        const std::wstring path = outDir + L"\\" + name + L".bmp";
        if (!saveTextureBmp(device.get(), ctx.get(), target.get(), {kW, kH}, path, true)) return 1;
        LOG("preview: %ls", path.c_str());
    }
    return 0;
}

int runControllerPreview(const std::wstring& outDir) {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                           device.put(), nullptr, ctx.put()));
    auto compileStage = [&](const char* entry, const char* target) {
        winrt::com_ptr<ID3DBlob> code, errors;
        if (FAILED(D3DCompile(shaders::kMesh, sizeof shaders::kMesh - 1, "mesh", nullptr, nullptr, entry, target, 0, 0,
                              code.put(), errors.put()))) {
            LOG("preview: mesh shader failed: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
        }
        return code;
    };
    auto vsCode = compileStage("vs", "vs_5_0");
    auto psCode = compileStage("ps", "ps_5_0");
    if (!vsCode || !psCode) return 1;
    winrt::com_ptr<ID3D11VertexShader> vs;
    winrt::com_ptr<ID3D11PixelShader> ps;
    winrt::com_ptr<ID3D11InputLayout> layout;
    device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, vs.put());
    device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, ps.put());
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(MeshVertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(MeshVertex, normal), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(MeshVertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(elements, 3, vsCode->GetBufferPointer(), vsCode->GetBufferSize(), layout.put());

    constexpr int kW = 900, kH = 900;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = kW;
    td.Height = kH;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    winrt::com_ptr<ID3D11Texture2D> target, depthTex;
    winrt::com_ptr<ID3D11RenderTargetView> rtv;
    winrt::com_ptr<ID3D11DepthStencilView> dsv;
    device->CreateTexture2D(&td, nullptr, target.put());
    device->CreateRenderTargetView(target.get(), nullptr, rtv.put());
    td.Format = DXGI_FORMAT_D32_FLOAT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    device->CreateTexture2D(&td, nullptr, depthTex.put());
    device->CreateDepthStencilView(depthTex.get(), nullptr, dsv.put());
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS;
    winrt::com_ptr<ID3D11DepthStencilState> depthState;
    device->CreateDepthStencilState(&dd, depthState.put());
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    winrt::com_ptr<ID3D11RasterizerState> raster;
    device->CreateRasterizerState(&rd, raster.put());
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_ANISOTROPIC;
    sd.MaxAnisotropy = 16;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    winrt::com_ptr<ID3D11SamplerState> sampler;
    device->CreateSamplerState(&sd, sampler.put());
    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(float) * 40;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    winrt::com_ptr<ID3D11Buffer> cb;
    device->CreateBuffer(&cbd, nullptr, cb.put());

    int saved = 0;
    for (int hand = 0; hand < 2; ++hand) {
        const ControllerModel model = loadControllerModel(device.get(), ctx.get(), ControllerKind::Crystal, hand);
        if (!model.mesh.valid()) continue;
        // Hand pose at the origin pointing forward; view from 25 cm in front, slightly above and to the side.
        const Pose hand0{};
        const Pose modelPose = compose(hand0, model.handToModel);
        const Vec3 eyePos{hand == 0 ? -0.12f : 0.12f, 0.10f, -0.22f};
        const Vec3 target3{0, -0.02f, 0.04f};
        const Vec3 f = target3 - eyePos;
        const float yaw = std::atan2(-f.x, -f.z);
        const float pitch = std::atan2(f.y, std::sqrt(f.x * f.x + f.z * f.z));
        const Pose eye{quatFromYaw(yaw) * quatFromAxisAngle({1, 0, 0}, pitch), eyePos};

        struct {
            float modelToEye[16];
            float modelToWorld[16];
            float tans[4];
            float depthRange[4];
        } c{};
        poseToRowMajor(compose(inverse(eye), modelPose), c.modelToEye);
        poseToRowMajor(modelPose, c.modelToWorld);
        c.tans[0] = c.tans[1] = c.tans[2] = c.tans[3] = 0.45f;
        c.depthRange[0] = 0.02f, c.depthRange[1] = 10.0f;
        ctx->UpdateSubresource(cb.get(), 0, nullptr, &c, 0, 0);

        const float clear[4] = {0.10f, 0.11f, 0.15f, 1};
        ctx->ClearRenderTargetView(rtv.get(), clear);
        ctx->ClearDepthStencilView(dsv.get(), D3D11_CLEAR_DEPTH, 1, 0);
        ID3D11RenderTargetView* rt = rtv.get();
        ctx->OMSetRenderTargets(1, &rt, dsv.get());
        ctx->OMSetDepthStencilState(depthState.get(), 0);
        const D3D11_VIEWPORT vp{0, 0, kW, kH, 0, 1};
        ctx->RSSetViewports(1, &vp);
        ctx->RSSetState(raster.get());
        ctx->IASetInputLayout(layout.get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11Buffer* vb = model.mesh.vertices.get();
        const UINT stride = sizeof(MeshVertex), offset = 0;
        ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        ID3D11Buffer* cbs = cb.get();
        ctx->VSSetShader(vs.get(), nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, &cbs);
        ctx->PSSetShader(ps.get(), nullptr, 0);
        ID3D11SamplerState* smp = sampler.get();
        ctx->PSSetSamplers(0, 1, &smp);
        ID3D11ShaderResourceView* srv = model.mesh.albedo.get();
        ctx->PSSetShaderResources(0, 1, &srv);
        ctx->Draw(model.mesh.vertexCount, 0);
        const std::wstring path = outDir + (hand == 0 ? L"\\controller_left.bmp" : L"\\controller_right.bmp");
        if (saveTextureBmp(device.get(), ctx.get(), target.get(), {kW, kH}, path, true)) ++saved;
    }
    return saved == 2 ? 0 : 1;
}

int runPanelPreview(const std::wstring& outDir) {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                           nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, ctx.put()));
    Panel panel;
    if (!panel.initialize(nullptr, device.get(), ctx.get())) return 1;
    Panel::State idle;
    idle.clock = L"14:32";
    Panel::State busy = idle;
    busy.hover = PanelElement::Screenshot;
    busy.theaterOn = true;
    busy.settingsOpen = true;
    busy.widgetsOpen = true;
    busy.windowsOpen = true;
    busy.passthroughOn = true;
    busy.record = RecordUiState::Recording;
    busy.recordSeconds = 83;
    busy.shot = ShotUiState::Saved;
    busy.keyboardOpen = true;
    busy.updateBadge = true;
    busy.battery[0] = 82;
    busy.battery[1] = 12;  // low: red
    busy.clock = L"12:48";
    busy.clockSuffix = L"PM";
    Panel::State oneController = idle;
    oneController.battery[1] = 64;
    const std::pair<const wchar_t*, Panel::State> states[] = {
        {L"panel_idle", idle}, {L"panel_busy", busy}, {L"panel_one_controller", oneController}};
    for (const auto& [name, state] : states) {
        ID3D11Texture2D* tex = panel.drawPreview(state);
        const std::wstring path = outDir + L"\\" + name + L".bmp";
        if (!saveTextureBmp(device.get(), ctx.get(), tex, {Panel::kWidth, Panel::kHeight}, path)) return 1;
    }

    // Settings sheet, one image per tab (the Audio tab lists this PC's real devices; nothing is changed).
    SettingsPanel settings;
    if (!settings.initialize(nullptr, device.get(), ctx.get())) return 1;
    SettingsPanel::State ss;
    ss.size = 0.45f;
    ss.sizeText = L"62°";
    ss.pictureNote = L"Any photo works. A 360° panorama (twice as wide as high) surrounds you.";
    ss.clock12 = true;
    ss.distance = 0.26f;
    ss.distanceText = L"1.4 m";
    ss.hover = {SettingsControl::Recenter};
    ss.pimaxValid = ss.pimaxLoaded = true;
    ss.volumeValid = true;
    ss.volume = 0.42f;
    ss.volumeText = L"42%";
    ss.volumeNote = L"Pimax (NVIDIA High Definition Audio)";
    ss.brightness = 0.75f;
    ss.brightnessText = L"75";
    ss.dimmingSupported = true;
    ss.dimming = 0.7f;
    ss.dimmingText = L"70%";
    ss.dimmingNote = L"Local dimming trial: 12 days left.";
    ss.headsetNote = L"Brightness and local dimming are part of the Pimax EVO profile (Le Mans Ultimate, Quality tab).";
    auto choice = [](const std::vector<pimax::Option>& options, int value, bool enabled) {
        SettingsPanel::Choice c;
        for (size_t i = 0; i < options.size(); ++i) {
            c.labels.push_back(options[i].label);
            if (options[i].value == value) c.selected = static_cast<int>(i);
        }
        c.enabled = enabled;
        return c;
    };
    ss.profilesAvailable = true;
    ss.profileTitle = L"Le Mans Ultimate";
    ss.profileTitles = {L"Default", L"Le Mans Ultimate", L"iRacing", L"Assetto Corsa Competizione", L"MSFS 2024",
                        L"DCS World", L"Beat Saber", L"Half-Life: Alyx", L"Automobilista 2", L"F1 25"};
    ss.currentProfile = 1;
    ss.renderRate = (0.85f - 0.5f) / 1.5f;
    ss.renderText = L"85%";
    ss.quad = choice(pimax::quadViewsOptions(), -1, true);
    ss.quadNote = L"Only for OpenXR games that support Quad Views.";
    ss.center = choice(pimax::centerRenderingOptions(), 0, true);
    ss.centerNote = L"Renders the edges of the view at a lower resolution.";
    ss.qualityNote = L"Games pick up changes when they start. A game can also have its own settings: the gear on its tile in Games.";
    ss.nameChips = {L"Le Mans Ultimate", L"iRacing", L"Assetto Corsa Competizione", L"Microsoft Flight Simulator 2024",
                    L"DCS World", L"Beat Saber"};
    ss.gameName = L"Assetto Corsa Competizione";
    ss.gameLoaded = true;
    ss.gameRender = choice(pimax::renderPresetOptions(), 3, true);
    ss.gameCustomRate = true;
    ss.gameRenderRate = (1.2f - 0.5f) / 1.5f;
    ss.gameRenderText = L"120%";
    ss.gameQuad = choice(pimax::quadViewsOptions(), 1, true);
    ss.gameCenter = choice(pimax::centerRenderingOptions(), -1, true);
    ss.gameSmoothing = true;
    ss.gameNote = L"Pimax applies these when it starts the game: from Pimax EVO, Pimax Play or Games here.";
    AudioDevices audio;
    audio.refresh();
    for (const auto& d : audio.outputs()) {
        if (d.id == audio.defaults().output[0]) ss.defaultOutput = static_cast<int>(ss.outputs.size());
        ss.outputs.push_back(d.name);
    }
    for (const auto& d : audio.inputs()) {
        if (d.id == audio.defaults().input[0]) ss.defaultInput = static_cast<int>(ss.inputs.size());
        ss.inputs.push_back(d.name);
    }
    ss.canRestore = true;
    ss.restoreText = L"Output: Speakers\nInput: Microphone";
    ss.version = L"0.2.0";
    ss.updateAvailable = true;
    ss.updateCanInstall = true;
    ss.updateTone = 1;
    ss.updateLine = L"Version 0.3.0 is available";
    ss.notesTitle = L"What's new in 0.3.0";
    ss.updateNotes = {L"What's Changed", L"• Virtual keyboard with latching keys", L"• Updates from GitHub",
                      L"• Shortcuts, hands-free mode, headset volume buttons, screens to you",
                      L"• Recording follows Pimax Play, forgiving clicks, minimized windows, optional repair task that "
                      L"puts the overlay back after a Pimax Play update",
                      L"• Repo hardening: least-privilege CI, pinned actions, contributor docs",
                      L"• Bump the actions group with 3 updates", L"New Contributors",
                      L"• someone made their first contribution", L"• The release notes scroll"};
    ss.handsFree = true;
    ss.screensToView = false;
    ss.swipeTyping = true;
    ss.autoRepair = true;
    // Recording: Pimax Play's capture settings.
    auto recChoice = [](std::vector<std::wstring> labels, int selected) {
        SettingsPanel::Choice c;
        c.labels = std::move(labels);
        c.selected = selected;
        return c;
    };
    ss.recResolution = recChoice({L"Auto", L"1080p", L"1440p", L"4K"}, 3);
    ss.recAspect = recChoice({L"Original", L"16:9", L"21:9", L"9:16"}, 1);
    ss.recEye = recChoice({L"Left eye", L"Right eye", L"Both eyes"}, 1);
    ss.recFps = recChoice({L"30 FPS", L"60 FPS"}, 0);
    ss.recBitrate = (35.0f - 5) / 45;
    ss.recBitrateText = L"35 Mbps";
    ss.recMic = true;
    ss.recWatermark = false;
    ss.shotEye = recChoice({L"Left eye", L"Right eye", L"Both eyes"}, 1);
    ss.shotFormat = recChoice({L"PNG", L"JPEG"}, 0);
    ss.recordingNote = L"Shared with Pimax Play (read when it starts) \u00B7 Videos\\PimaxEVO\\Recordings";
    ss.shortcuts = {{L"Show / hide overlay", {L"Ctrl+Alt+F9", L"Fanatec CSL DD: Button 12"}, {false, false}},
                    {L"Recenter", {L"F10", L"Fanatec CSL DD: Button 7"}, {false, true}},
                    {L"Hands-free mode", {L"", L""}, {}},
                    {L"Show / hide widgets", {L"Ctrl+Shift+W", L"Xbox: Y"}, {}},
                    {L"Show / hide pinned windows", {L"", L""}, {}},
                    {L"Passthrough", {L"F11", L""}, {}},
                    {L"Theater mode", {L"", L""}, {}},
                    {L"Screenshot", {L"Print Screen", L""}, {}},
                    {L"Start / stop recording", {L"", L"Heusinkveld Ultimate+: Button 3"}, {}}};
    ss.captureRow = 2;
    ss.captureColumn = 1;
    ss.shortcutNote = L"Fanatec CSL DD isn't plugged in. Shortcuts work over games too; the game still gets the key.";
    ss.shortcutNoteWarn = true;
    const std::pair<const wchar_t*, SettingsTab> tabs[] = {
        {L"settings_display", SettingsTab::Display}, {L"settings_overlay", SettingsTab::Overlay},
        {L"settings_shortcuts", SettingsTab::Shortcuts}, {L"settings_headset", SettingsTab::Headset},
        {L"settings_quality", SettingsTab::Quality}, {L"settings_audio", SettingsTab::Audio},
        {L"settings_updates", SettingsTab::Updates}, {L"settings_tips", SettingsTab::Tips},
        {L"settings_recording", SettingsTab::Recording}, {L"settings_game", SettingsTab::Game}};
    for (const auto& [name, tab] : tabs) {
        ss.tab = tab;
        ID3D11Texture2D* tex = settings.drawPreview(ss);
        saveTextureBmp(device.get(), ctx.get(), tex, {SettingsPanel::kWidth, SettingsPanel::kHeight}, outDir + L"\\" + name + L".bmp");
    }
    // Quality tab: changed profile, the profile list asking to confirm a switch, a new profile's name.
    auto saveSettings = [&](const wchar_t* name) {
        saveTextureBmp(device.get(), ctx.get(), settings.drawPreview(ss), {SettingsPanel::kWidth, SettingsPanel::kHeight},
                       outDir + L"\\" + name + L".bmp");
    };
    ss.tab = SettingsTab::Tips;
    ss.tipsScroll = 10000;  // to the end
    saveSettings(L"settings_tips_scrolled");
    ss.tipsScroll = 0;
    ss.tab = SettingsTab::Updates;
    ss.notesScroll = 10000;  // to the end
    saveSettings(L"settings_updates_scrolled");
    ss.notesScroll = 0;
    ss.tab = SettingsTab::Quality;
    ss.profileModified = true;
    ss.quad = choice(pimax::quadViewsOptions(), 1, true);
    ss.hover = {SettingsControl::QuadViews, 3};
    saveSettings(L"settings_quality_modified");
    ss.qualityView = QualityView::Profiles;
    ss.confirmProfile = 2;
    ss.profileDeletable.assign(ss.profileTitles.size(), true);
    ss.profileDeletable[0] = ss.profileDeletable[1] = false;
    ss.hover = {SettingsControl::ProfileItem, 4};
    saveSettings(L"settings_profiles");
    ss.confirmProfile = -1;
    ss.deleteProfile = 3;
    ss.hover = {SettingsControl::ProfileDelete, 3};
    saveSettings(L"settings_profiles_delete");
    ss.deleteProfile = -1;
    ss.qualityView = QualityView::NewProfile;
    ss.newName = L"Assetto Corsa";
    ss.newNameNote = L"Type the name on the virtual keyboard. Enter creates the profile, Esc cancels.";
    ss.hover = {SettingsControl::NameChip, 2};
    saveSettings(L"settings_new_profile");
    ss.profilesAvailable = false;
    ss.profileModified = false;
    ss.qualityView = QualityView::Main;
    ss.hover = {};
    saveSettings(L"settings_quality_play");

    // Recording with a hovered toggle and Play's settings missing; Overlay with an old repair task.
    ss.tab = SettingsTab::Recording;
    ss.hover = {SettingsControl::RecWatermark};
    ss.recordingNote = L"Pimax Play's settings not found: changes last until restart";
    ss.recordingNoteWarn = true;
    saveSettings(L"settings_recording_warn");
    ss.hover = {};
    ss.tab = SettingsTab::Overlay;
    ss.autoRepair = false;
    ss.autoRepairNote = L"The installed repair task is from before this switch and still repairs: run install.cmd from this version once.";
    saveSettings(L"settings_overlay_repair_old");
    ss.autoRepairNote.clear();
    ss.autoRepair = true;

    // Updates tab while downloading, and for a developer build.
    ss.tab = SettingsTab::Updates;
    ss.updateLine = L"Downloading 0.3.0… 42%";
    ss.updateProgress = 42;
    ss.updateBusy = true;
    saveTextureBmp(device.get(), ctx.get(), settings.drawPreview(ss), {SettingsPanel::kWidth, SettingsPanel::kHeight},
                   outDir + L"\\settings_updates_busy.bmp");
    ss.updateProgress = -1;
    ss.updateBusy = false;
    ss.updateAvailable = false;
    ss.updateNotes.clear();
    ss.updateTone = 0;
    ss.updateLine = L"Up to date · checked at 14:02";
    ss.updateNote = L"Developer build in D:\\src\\bin: update it with scripts\\deploy.ps1.";
    saveTextureBmp(device.get(), ctx.get(), settings.drawPreview(ss), {SettingsPanel::kWidth, SettingsPanel::kHeight},
                   outDir + L"\\settings_updates_dev.bmp");

    // Plugins sheet: the plugins, a plugin's tabs and pages. Widget pictures are drawn with demo data.
    WidgetsPanel widgetsPanel;
    if (!widgetsPanel.initialize(nullptr, device.get(), ctx.get())) return 1;
    auto racing = widgets::makeRacingWidgets();
    auto systemWidgets = widgets::makeSystemWidgets();
    sim::Snapshot demoSim;
    sim::Derived demoDerived;
    sim::makeDemo(100.0, demoSim, demoDerived);
    sys::Snapshot demoSystem;
    sys::makeDemo(100.0, demoSystem);
    auto findWidget = [&](const std::string& key) -> widgets::Widget* {
        const std::string id = key.substr(key.find('/') + 1);
        auto& list = key.rfind(widgets::kSystemPluginId, 0) == 0 ? systemWidgets : racing;
        for (auto& w : list) {
            if (w->info().id == id) return w.get();
        }
        return nullptr;
    };
    // Keys like WidgetHost's: "w:<plugin/widget>" in Standard, "t:<style>:<transparent>:<plugin/widget>".
    widgetsPanel.setThumbnailPainter([&](const std::string& key, widgets::Canvas& cv) {
        widgets::Style style = widgets::Style::Standard;
        bool transparent = false;
        std::string widgetKey = key.substr(2);
        if (key[0] == 't') {
            style = static_cast<widgets::Style>(key[2] - '0');
            transparent = key[4] == '1';
            widgetKey = key.substr(6);
        }
        widgets::Widget* w = findWidget(widgetKey);
        if (!w) return;
        const auto options = widgets::defaultOptions(w->info());
        cv.begin(style, transparent, 1.0f);
        w->draw(cv, {demoSim, demoDerived, options, 100.0, &demoSystem});
        cv.end();
    });
    auto thumb = [&](const std::string& key, widgets::Style style = widgets::Style::Standard, bool transparent = false,
                     bool themed = false) {
        widgets::Thumbnail t;
        widgets::Widget* w = findWidget(key);
        if (!w) return t;
        t.key = themed ? "t:" + std::to_string(static_cast<int>(style)) + (transparent ? ":1:" : ":0:") + key : "w:" + key;
        w->canvasSize(widgets::defaultOptions(w->info()), style, t.width, t.height);
        t.version = 1;
        return t;
    };
    WidgetsPanel::State ws;
    ws.plugins = {{L"Le Mans Ultimate", L"Delta, lap times, relative, standings, fuel and energy, tyres, inputs, gear and revs, a "
                                  L"proximity radar and damage, from the game's telemetry.",
                   L"Built in · 4 of 10 widgets on", L"", true, false, false},
                  {L"System", L"Frame rate and frame time, stability, the headset's settings, GPU, CPU, memory, a clock and "
                              L"the session time.",
                   L"Built in · 3 of 10 widgets on", L"", true, false, false},
                  {L"Track map", L"A map of the track with every car on it.", L"v1.0 · Example · 1 of 1 widgets on", L"Running",
                   true, false, true},
                  {L"Spotter", L"Calls out cars alongside.", L"v0.3 · Someone · 0 of 2 widgets on",
                   L"Stopped 3 times; switch it off and on to retry", true, true, false},
                  {L"Weather", L"", L"v2.1 · Installed · 0 of 1 widgets on", L"Off", false, false, false}};
    ws.hover = {WidgetsControl::PluginOpen, 1};
    ws.message = L"Installed Track map. Switch it on to start it.";
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_plugins.bmp");
    ws.message.clear();

    ws.view = WidgetsView::Plugin;
    ws.pluginName = L"System";
    ws.pluginOn = true;
    ws.tabs = {WidgetsTab::Widgets, WidgetsTab::Look, WidgetsTab::Presets, WidgetsTab::About};
    const char* systemIds[] = {"fps", "frametime", "stability", "headset", "gpu", "cpu", "power", "memory", "summary", "clock", "session"};
    for (size_t i = 0; i < std::size(systemIds); ++i) {
        widgets::Widget* w = findWidget(std::string(widgets::kSystemPluginId) + "/" + systemIds[i]);
        ws.widgets.push_back({w ? w->info().name : L"?", i == 0 ? L"With your head" : L"In place", i == 0 || i == 4 || i == 8,
                              thumb(std::string(widgets::kSystemPluginId) + "/" + systemIds[i])});
    }
    ws.hover = {WidgetsControl::WidgetOpen, 4};
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_list.bmp");
    ws.scroll = WidgetsPanel::maxScroll(ws);
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_list_scrolled.bmp");
    ws.scroll = 0;

    ws.tab = WidgetsTab::Look;
    ws.allAnchor = 1;
    ws.hover = {WidgetsControl::Style, 2};
    for (int k = 0; k < widgets::kStyleCount; ++k) {
        const auto style = static_cast<widgets::Style>(k);
        ws.themes.push_back({widgets::styleName(style), widgets::styleDescription(style),
                             thumb(std::string(widgets::kSystemPluginId) + "/gpu", style, false, true)});
    }
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_look.bmp");
    ws.transparent = true;
    ws.style = 3;
    for (int k = 0; k < widgets::kStyleCount; ++k) {
        ws.themes[k].thumb = thumb(std::string(widgets::kSystemPluginId) + "/gpu", static_cast<widgets::Style>(k), true, true);
    }
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_look_transparent.bmp");

    ws.tab = WidgetsTab::Presets;
    ws.hover = {WidgetsControl::PresetItem, 2};
    ws.presets = {L"Default", L"GT3 endurance", L"Hypercar night", L"Minimal"};
    ws.activePreset = 1;
    ws.gameName = L"le mans ultimate.exe";
    ws.gameLinked = true;
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_presets.bmp");
    ws.view = WidgetsView::NewPreset;
    ws.newName = L"Rain";
    ws.newNameNote = L"Type the name on the virtual keyboard. Enter creates the preset, Esc cancels.";
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_newpreset.bmp");

    ws.view = WidgetsView::Widget;
    ws.hover = {WidgetsControl::Opacity, 1};
    ws.widgetName = L"Standings";
    ws.widgetDescription = L"Positions by class: your class in full, the others' leaders";
    ws.options = {{L"Your class", {L"7 rows", L"9 rows", L"12 rows"}, 1},
                  {L"Other classes", {L"None", L"1 row", L"2 rows", L"3 rows"}, 3},
                  {L"Names", {L"Full", L"Short"}, 0}};
    ws.locked = true;
    // The plugin's theme, or one of its own.
    auto widgetThemes = [&](const char* id) {
        const std::string key = std::string(widgets::kBuiltinPluginId) + "/" + id;
        ws.widgetThemes = {{L"As global", L"Now Standard", thumb(key, widgets::Style::Standard, false, true)}};
        for (int k = 0; k < widgets::kStyleCount; ++k) {
            const auto style = static_cast<widgets::Style>(k);
            ws.widgetThemes.push_back({widgets::styleName(style), widgets::styleDescription(style), thumb(key, style, false, true)});
        }
    };
    widgetThemes("standings");
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_page.bmp");
    ws.scroll = WidgetsPanel::maxScroll(ws);
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_page_scrolled.bmp");
    ws.scroll = 0;
    ws.widgetName = L"Damage";
    ws.widgetDescription = L"The car from above with its damaged body, suspension and wheels labeled, and aero damage in %";
    ws.options.clear();
    ws.hover = {WidgetsControl::WidgetStyle, 3};
    ws.widgetStyle = 2;
    widgetThemes("damage");
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_page_theme.bmp");
    ws.widgetThemes.clear();

    // Le Mans Ultimate's shortcut.
    ws.view = WidgetsView::Plugin;
    ws.pluginName = L"Le Mans Ultimate";
    ws.tabs = {WidgetsTab::Widgets, WidgetsTab::Look, WidgetsTab::Presets, WidgetsTab::Shortcuts, WidgetsTab::About};
    ws.tab = WidgetsTab::Shortcuts;
    ws.hover = {WidgetsControl::ShortcutClear, 1};
    for (const auto& d : widgets::racingShortcuts()) ws.shortcuts.push_back({d.name, {L"", L"MOZA R5 Base: Button 19"}, {}, d.description});
    ws.shortcutNote = L"Shortcuts work over games too. The game still gets the key or button.";
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_shortcuts.bmp");

    // An installed plugin: its own settings, About with Remove.
    ws.view = WidgetsView::Plugin;
    ws.pluginName = L"Track map";
    ws.tabs = {WidgetsTab::Widgets, WidgetsTab::Look, WidgetsTab::Presets, WidgetsTab::Settings, WidgetsTab::About};
    ws.tab = WidgetsTab::Settings;
    ws.hover = {WidgetsControl::Setting, 16 + 1};
    ws.settings = {{L"Units", {L"Metric", L"Imperial"}, 0},
                   {L"Cars shown", {L"All", L"My class", L"Nearby"}, 1},
                   {L"Rotate", {L"North up", L"Heading up"}, 1},
                   {L"Names", {L"Off", L"Initials", L"Full"}, 0}};
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_settings.bmp");
    ws.tab = WidgetsTab::About;
    ws.hover = {WidgetsControl::Remove};
    ws.aboutText = L"A map of the track with every car on it, colored by class.";
    ws.about = {{L"Version", L"1.0"}, {L"Author", L"Example"}, {L"Status", L"Running"},
                {L"Folder", L"C:\\Users\\you\\AppData\\Local\\PVRBetterOverlay\\plugins\\example.trackmap"}, {L"Widgets", L"1 (1 on)"}};
    ws.removable = true;
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_about.bmp");
    ws.view = WidgetsView::Import;
    ws.hover = {WidgetsControl::ImportItem, 0};
    ws.imports = {L"pvrbo-trackmap-1.0.zip", L"spotter-plugin"};
    saveTextureBmp(device.get(), ctx.get(), widgetsPanel.drawPreview(ws), {WidgetsPanel::kWidth, WidgetsPanel::kHeight},
                   outDir + L"\\widgets_import.bmp");

    // Windows sheet and a window's bar.
    WindowsPanel windowsPanel;
    if (!windowsPanel.initialize(nullptr, device.get(), ctx.get())) return 1;
    WindowsPanel::State wn;
    wn.rows = {{L"#general - Discord", L"In place", true, true},
               {L"Twitch - Chat", L"With your head", false, true},
               {L"OBS 30.2.0 - Profile: Racing", L"Minimized", false, true},
               {L"Spotify Premium", L"Closed: comes back when it opens", true, false}};
    wn.hover = {WindowsControl::RowOpen, 1};
    saveTextureBmp(device.get(), ctx.get(), windowsPanel.drawPreview(wn), {WindowsPanel::kWidth, WindowsPanel::kHeight},
                   outDir + L"\\windows_list.bmp");
    WindowsPanel::State empty;
    saveTextureBmp(device.get(), ctx.get(), windowsPanel.drawPreview(empty), {WindowsPanel::kWidth, WindowsPanel::kHeight},
                   outDir + L"\\windows_empty.bmp");
    wn.tab = WindowsTab::Open;
    wn.hover = {WindowsControl::OpenItem, 2};
    wn.open = {{L"#general - Discord", L"discord.exe", true},
               {L"README.md - PVRBetterOverlay - Visual Studio Code", L"code.exe", false},
               {L"Le Mans Ultimate - Steam Community - Google Chrome", L"chrome.exe", false},
               {L"Calculator", L"applicationframehost.exe", false}};
    wn.message = L"Added “#general - Discord” beside your screens.";
    saveTextureBmp(device.get(), ctx.get(), windowsPanel.drawPreview(wn), {WindowsPanel::kWidth, WindowsPanel::kHeight},
                   outDir + L"\\windows_open.bmp");
    wn.view = WindowsView::Window;
    wn.hover = {WindowsControl::Remove};
    wn.title = L"#general - Discord";
    wn.detail = L"discord.exe · In place";
    wn.present = wn.pinned = true;
    wn.opacity = 1;
    saveTextureBmp(device.get(), ctx.get(), windowsPanel.drawPreview(wn), {WindowsPanel::kWidth, WindowsPanel::kHeight},
                   outDir + L"\\windows_page.bmp");
    // Hands-free progress rings and the volume indicator.
    HudPanel hud;
    if (!hud.initialize(nullptr, device.get(), ctx.get())) return 1;
    const std::pair<const wchar_t*, HudPanel::Ring> rings[] = {{L"hud_ring_pressing", {0.6f, 0, false, false, true}},
                                                               {L"hud_ring_toggle", {1, 0.45f, true, false, true}},
                                                               {L"hud_ring_hold", {1, 1, true, true, true}}};
    for (const auto& [name, ring] : rings) {
        saveTextureBmp(device.get(), ctx.get(), hud.drawRingPreview(ring), {HudPanel::kRingSize, HudPanel::kRingSize},
                       outDir + L"\\" + name + L".bmp");
    }
    saveTextureBmp(device.get(), ctx.get(), hud.drawVolumePreview({42, false}), {HudPanel::kVolumeWidth, HudPanel::kVolumeHeight},
                   outDir + L"\\hud_volume.bmp");
    saveTextureBmp(device.get(), ctx.get(), hud.drawVolumePreview({42, true}), {HudPanel::kVolumeWidth, HudPanel::kVolumeHeight},
                   outDir + L"\\hud_volume_muted.bmp");
    WindowBar bar;
    if (!bar.initialize(nullptr, device.get(), ctx.get())) return 1;
    WindowBar::State bs;
    bs.title = L"#general - Discord";
    bs.pinned = true;
    bs.hover = BarElement::Grab;
    saveTextureBmp(device.get(), ctx.get(), bar.drawPreview(bs), {WindowBar::kWidth, WindowBar::kHeight},
                   outDir + L"\\window_bar.bmp");
    bs.hover = BarElement::Remove;
    bs.pinned = false;
    saveTextureBmp(device.get(), ctx.get(), bar.drawPreview(bs), {WindowBar::kWidth, WindowBar::kHeight},
                   outDir + L"\\window_bar_remove.bmp");
    bs.minimized = true;
    bs.pinned = true;
    bs.hover = BarElement::Restore;
    saveTextureBmp(device.get(), ctx.get(), bar.drawPreview(bs), {WindowBar::kWidth, WindowBar::kHeight},
                   outDir + L"\\window_bar_minimized.bmp");
    NoticePanel notice;
    if (!notice.initialize(nullptr, device.get(), ctx.get())) return 1;
    NoticePanel::State ns{L"“Administrator: Windows PowerShell” runs as administrator",
                          L"Windows doesn't let the overlay click or type in it. Use your mouse and keyboard for it, or "
                          L"click another window first."};
    saveTextureBmp(device.get(), ctx.get(), notice.drawPreview(ns), {NoticePanel::kWidth, NoticePanel::kHeight},
                   outDir + L"\\notice_admin.bmp");

    // Keyboard: Ctrl and Shift latched, a key under the laser, one held by a trigger.
    KeyboardPanel keyboard;
    if (!keyboard.initialize(nullptr, device.get(), ctx.get())) return 1;
    KeyboardPanel::State ks;
    ks.keys.assign(keyboardKeys().size(), 0);
    for (size_t i = 0; i < keyboardKeys().size(); ++i) {
        const auto vk = keyboardKeys()[i].vk;
        if (vk == VK_LCONTROL || vk == VK_LSHIFT) ks.keys[i] = KeyboardPanel::kLatched | KeyboardPanel::kDown;
        if (vk == VK_ESCAPE) ks.keys[i] = KeyboardPanel::kHover | KeyboardPanel::kDown;
        if (vk == 'K') ks.keys[i] = KeyboardPanel::kHover;
    }
    ks.shift = true;
    saveTextureBmp(device.get(), ctx.get(), keyboard.drawPreview(ks), {KeyboardPanel::kWidth, KeyboardPanel::kHeight},
                   outDir + L"\\keyboard_shift.bmp");
    ks = {};
    ks.keys.assign(keyboardKeys().size(), 0);
    saveTextureBmp(device.get(), ctx.get(), keyboard.drawPreview(ks), {KeyboardPanel::kWidth, KeyboardPanel::kHeight},
                   outDir + L"\\keyboard_idle.bmp");
    // A swipe through "hello", with the words of the one before it.
    ks.choices = {L"will", L"well", L"we'll", L"Will"};
    ks.chosen = 1;
    ks.hoverChoice = 2;
    for (const SwipePoint p : {SwipePoint{7.3f, 3.5f}, {5.5f, 3.1f}, {4.1f, 2.6f}, {4.4f, 2.8f}, {8.0f, 3.3f}, {10.3f, 3.5f}, {10.1f, 2.6f}}) {
        ks.trails[1].push_back(p);
    }
    saveTextureBmp(device.get(), ctx.get(), keyboard.drawPreview(ks), {KeyboardPanel::kWidth, KeyboardPanel::kHeight},
                   outDir + L"\\keyboard_swipe.bmp");
    ks.trails[1].clear();
    ks.choices = {L"+ Add \u201C\u0440\u043E\u0437\u0440\u044F\u0434\u0436\u0435\u043D\u0438\u0439\u201D"};
    ks.chosen = ks.hoverChoice = -1;
    saveTextureBmp(device.get(), ctx.get(), keyboard.drawPreview(ks), {KeyboardPanel::kWidth, KeyboardPanel::kHeight},
                   outDir + L"\\keyboard_add_word.bmp");

    // File picker, with made-up folders and pictures.
    PickerPanel picker;
    if (!picker.initialize(nullptr, device.get(), ctx.get())) return 1;
    std::vector<FilePlace> places = {{FilePlace::Kind::Pictures, L"Pictures", L"C:\\Users\\me\\Pictures"},
                                     {FilePlace::Kind::Desktop, L"Desktop", L"C:\\Users\\me\\Desktop"},
                                     {FilePlace::Kind::Downloads, L"Downloads", L"C:\\Users\\me\\Downloads"},
                                     {FilePlace::Kind::Drive, L"C:  Windows", L"C:\\"},
                                     {FilePlace::Kind::Drive, L"D:  Games and recordings", L"D:\\"},
                                     {FilePlace::Kind::Removable, L"E:  CAMERA", L"E:\\"},
                                     {FilePlace::Kind::Network, L"N:", L"N:\\"}};
    FileListing pictures;
    pictures.folder = L"C:\\Users\\me\\Pictures\\Holidays";
    for (const wchar_t* name : {L"2025 Norway", L"2026 Alps", L"Panoramas"}) pictures.entries.push_back({name, true, {}});
    for (int i = 1; i <= 20; ++i) {
        pictures.entries.push_back({i == 3 ? L"A very long name that a phone, a download or a camera made up for a photo of a mountain lake.jpeg"
                                           : L"IMG_" + std::to_wstring(2040 + i) + L".jpg",
                                    false, L"24/08/2026  ·  " + std::to_wstring(2 + i % 5) + L".4 MB"});
    }
    const auto savePicker = [&](const PickerPanel::State& s, const FileListing& listing, const wchar_t* name) {
        saveTextureBmp(device.get(), ctx.get(), picker.drawPreview(s, listing, places), {PickerPanel::kWidth, PickerPanel::kHeight},
                       outDir + L"\\" + name + L".bmp");
    };
    PickerPanel::State ps;
    ps.folder = pictures.folder;
    ps.hover = {PickerControl::Entry, 1};
    savePicker(ps, pictures, L"picker");
    ps.selected = 5;
    ps.scroll = 200;
    ps.hover = {PickerControl::Open};
    savePicker(ps, pictures, L"picker_selected");
    FileListing unreadable;
    unreadable.folder = L"E:\\";
    unreadable.failed = true;
    for (int i = 0; i < 6; ++i) places.push_back({FilePlace::Kind::Drive, std::wstring(1, static_cast<wchar_t>(L'P' + i)) + L":", L"P:\\"});
    PickerPanel::State failed;
    failed.folder = unreadable.folder;
    failed.placeScroll = PickerPanel::maxPlaceScroll(places.size()) / 2;
    failed.hover = {PickerControl::Cancel};
    savePicker(failed, unreadable, L"picker_failed");

    // Games sheet with the real library (covers download into the cache on first use).
    GameLibrary library;
    library.refresh();
    uint64_t version = 0, lastVersion = ~0ull;
    for (int i = 0; i < 150; ++i) {  // until the list and covers stop changing, up to ~15 s
        Sleep(100);
        library.games(&version);
        if (!library.loading() && version == lastVersion && i > 20) break;
        lastVersion = version;
    }
    const auto games = library.games(&version);
    GamesPanel sheet;
    if (!sheet.initialize(nullptr, device.get(), ctx.get())) return 1;
    GamesPanel::State gs;
    gs.gamesVersion = version;
    gs.hover = 1;
    ID3D11Texture2D* tex = sheet.drawPreview(gs, games);
    if (!saveTextureBmp(device.get(), ctx.get(), tex, {GamesPanel::kWidth, GamesPanel::kHeight}, outDir + L"\\games.bmp")) {
        return 1;
    }
    gs.scroll = sheet.maxScroll(games.size());
    gs.hover = GamesPanel::kClose;
    tex = sheet.drawPreview(gs, games);
    saveTextureBmp(device.get(), ctx.get(), tex, {GamesPanel::kWidth, GamesPanel::kHeight}, outDir + L"\\games_scrolled.bmp");
    return 0;
}

int runCaptureSettings(const std::wstring& seconds) {
    CaptureSettings c;
    const bool found = loadCaptureSettings(c);
    LOG("capture settings (%ls):", found ? L"from Pimax Play" : L"Pimax Play's file not found, defaults");
    LOG("  record: resolution %ls, aspect %ls, eye %ls, %d fps, %d Mbps, mic %d, watermark %d", c.resolution.c_str(),
        c.aspect.c_str(), c.eye.c_str(), c.fps, c.bitrateMbps, c.mic, c.watermark);
    LOG("  record folder %ls", c.recordDir.c_str());
    LOG("  screenshot: eye %ls, %ls, folder %ls", c.screenshotEye.c_str(), c.screenshotFormat.c_str(), c.screenshotDir.c_str());
    LOG("  command: PimaxToolkit %ls", recordArguments(c, c.recordDir, false).c_str());
    const int secs = std::clamp(_wtoi(seconds.c_str()), 0, 600);
    if (secs > 0) {
        CaptureWatch watch;
        watch.start();
        for (int i = 0; i < secs * 4; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(250));
        LOG("  Pimax Play capturing at the end: %d", watch.active());
    }
    return found ? 0 : 1;
}

int runQualityTest(const std::wstring& outFile) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, outFile.c_str(), L"w, ccs=UTF-8") != 0 || !f) return 2;
    GameLibrary library;
    QualitySettings quality(library);
    // Jobs run in order on the library's thread: wait for everything queued so far.
    auto settle = [&] {
        HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        library.post([done](PiService*) { SetEvent(done); });
        WaitForSingleObject(done, 30000);
        CloseHandle(done);
    };
    int failures = 0;
    auto check = [&](bool ok, const wchar_t* what) {
        fwprintf(f, L"%ls %ls\n", ok ? L"ok  " : L"FAIL", what);
        if (!ok) ++failures;
    };
    auto dump = [&](const wchar_t* when) {
        const QualityState q = quality.state();
        fwprintf(f, L"[%ls] profile=%hs (%ls) modified=%d rate=%.3f level=%d quad=%d center=%d asw=%d bright=%d dim=%.1f msg=%ls\n",
                 when, q.currentId.c_str(), q.currentTitle().c_str(), q.modified, q.renderRate, q.renderLevel, q.quadLevel,
                 q.centerLevel, q.smartSmoothing, q.brightness, q.dimming, q.message.c_str());
        return q;
    };
    quality.refresh();
    settle();
    const QualityState start = dump(L"start");
    if (!start.valid || !start.profilesAvailable) {
        fwprintf(f, L"no Pimax EVO profiles; nothing tested\n");
        fclose(f);
        return 1;
    }
    if (start.modified) {
        fwprintf(f, L"the active profile has unsaved changes; not testing\n");
        fclose(f);
        return 1;
    }
    const std::wstring testName = L"PVRBetterOverlay test";
    quality.createProfile(testName);
    settle();
    QualityState q = dump(L"created");
    const std::string testId = q.currentId;
    check(q.currentTitle() == testName && testId != start.currentId, L"new profile is active");
    check(!q.modified, L"new profile not modified");
    check(std::fabs(q.renderRate - start.renderRate) < 0.001f && q.centerLevel == start.centerLevel, L"new profile keeps the settings");

    const float changed = start.renderRate + 0.05f;
    quality.setRenderRate(changed);
    settle();
    q = dump(L"changed");
    check(q.modified && std::fabs(q.renderRate - changed) < 0.001f, L"change marks it modified");
    quality.revertProfile();
    settle();
    q = dump(L"reverted");
    check(!q.modified && std::fabs(q.renderRate - start.renderRate) < 0.001f, L"revert restores the saved value");

    quality.setRenderRate(changed);
    quality.setCenterRendering(-1);
    quality.saveProfile();
    settle();
    q = dump(L"saved");
    check(!q.modified && std::fabs(q.renderRate - changed) < 0.001f && q.centerLevel == -1, L"save keeps the new values");

    quality.switchProfile(start.currentId);
    settle();
    q = dump(L"switched back");
    check(q.currentId == start.currentId && !q.modified, L"original profile active again, not modified");
    check(std::fabs(q.renderRate - start.renderRate) < 0.001f && q.centerLevel == start.centerLevel &&
              q.quadLevel == start.quadLevel && q.smartSmoothing == start.smartSmoothing && q.brightness == start.brightness,
          L"original settings applied");

    quality.switchProfile(testId);
    settle();
    q = dump(L"test profile again");
    check(std::fabs(q.renderRate - changed) < 0.001f && q.centerLevel == -1, L"switching applies the saved test profile");
    quality.switchProfile(start.currentId);
    quality.deleteProfile(testId);
    settle();
    q = dump(L"end");
    const bool gone = std::none_of(q.profiles.begin(), q.profiles.end(), [&](const ProfileInfo& p) { return p.id == testId; });
    check(gone, L"test profile deleted");
    check(q.currentId == start.currentId && !q.modified && std::fabs(q.renderRate - start.renderRate) < 0.001f &&
              q.centerLevel == start.centerLevel,
          L"back where it started");
    fwprintf(f, L"%d failure(s)\n", failures);
    fclose(f);
    return failures == 0 ? 0 : 1;
}

int runGamesList(const std::wstring& outFile) {
    GameLibrary library;
    library.refresh();
    for (int i = 0; i < 300 && library.loading(); ++i) Sleep(100);
    const auto games = library.games();
    QualitySettings quality(library);  // reads only
    quality.refresh();
    QualityState q;
    for (int i = 0; i < 50 && !(q = quality.state()).loaded; ++i) Sleep(100);
    FILE* f = nullptr;
    if (_wfopen_s(&f, outFile.c_str(), L"w, ccs=UTF-8") != 0 || !f) return 2;
    fwprintf(f, L"pimax valid=%d brightness=%d dimming=%.1f render=%d/%.2f quad=%d center=%d asw=%d\n", q.valid, q.brightness,
             q.dimming, q.renderLevel, q.renderRate, q.quadLevel, q.centerLevel, q.smartSmoothing);
    fwprintf(f, L"profiles=%d current=%hs (%ls) modified=%d\n", q.profilesAvailable, q.currentId.c_str(),
             q.currentTitle().c_str(), q.modified);
    for (const auto& p : q.profiles) fwprintf(f, L"  profile %hs | %ls\n", p.id.c_str(), p.title.c_str());
    fwprintf(f, L"%zu games\n", games.size());
    for (const auto& g : games) {
        fwprintf(f, L"%ls | %ls | %ls | %ls | %ls\n", g.id.c_str(), g.name.c_str(), g.source.c_str(), g.route.c_str(),
                 g.icon.c_str());
    }
    fclose(f);
    return games.empty() ? 1 : 0;
}

int runExtractFrames(const std::wstring& video, const std::wstring& outDir) {
    if (FAILED(MFStartup(MF_VERSION))) return 1;
    winrt::com_ptr<IMFAttributes> attrs;
    MFCreateAttributes(attrs.put(), 1);
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);  // lets the reader convert to RGB32
    winrt::com_ptr<IMFSourceReader> reader;
    HRESULT hr = MFCreateSourceReaderFromURL(video.c_str(), attrs.get(), reader.put());
    if (FAILED(hr)) {
        LOG("extract: cannot open %ls (0x%08lx)", video.c_str(), hr);
        return 1;
    }
    const DWORD stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    winrt::com_ptr<IMFMediaType> type;
    MFCreateMediaType(type.put());
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(reader->SetCurrentMediaType(stream, nullptr, type.get()))) return 1;
    winrt::com_ptr<IMFMediaType> actual;
    reader->GetCurrentMediaType(stream, actual.put());
    UINT32 w = 0, h = 0;
    MFGetAttributeSize(actual.get(), MF_MT_FRAME_SIZE, &w, &h);

    int saved = 0;
    for (const int seconds : {1, 2, 8, 20, 40}) {
        PROPVARIANT pos;
        PropVariantInit(&pos);
        pos.vt = VT_I8;
        pos.hVal.QuadPart = static_cast<LONGLONG>(seconds) * 10'000'000;
        reader->SetCurrentPosition(GUID_NULL, pos);
        DWORD flags = 0;
        LONGLONG ts = 0;
        winrt::com_ptr<IMFSample> sample;
        if (FAILED(reader->ReadSample(stream, 0, nullptr, &flags, &ts, sample.put())) || !sample) continue;
        winrt::com_ptr<IMFMediaBuffer> buffer;
        sample->ConvertToContiguousBuffer(buffer.put());
        BYTE* data = nullptr;
        LONG pitch = 0;
        winrt::com_ptr<IMF2DBuffer> buffer2d;
        bool locked2d = SUCCEEDED(buffer->QueryInterface(IID_PPV_ARGS(buffer2d.put()))) &&
                        SUCCEEDED(buffer2d->Lock2D(&data, &pitch));
        DWORD length = 0;
        if (!locked2d) {
            buffer->Lock(&data, nullptr, &length);
            // Decoded surfaces can be padded; derive the real row pitch from the buffer size.
            pitch = static_cast<LONG>(length / h);
            LOG("extract: contiguous buffer %lu bytes, pitch %ld (width*4 = %u)", length, pitch, w * 4);
        }
        const std::wstring path = outDir + L"\\frame_" + std::to_wstring(seconds) + L"s.bmp";
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
            BITMAPFILEHEADER fh{};
            BITMAPINFOHEADER ih{};
            ih.biSize = sizeof ih;
            ih.biWidth = static_cast<LONG>(w);
            ih.biHeight = -static_cast<LONG>(h);
            ih.biPlanes = 1;
            ih.biBitCount = 32;
            fh.bfType = 0x4D42;
            fh.bfOffBits = sizeof fh + sizeof ih;
            fh.bfSize = fh.bfOffBits + w * h * 4;
            fwrite(&fh, sizeof fh, 1, f);
            fwrite(&ih, sizeof ih, 1, f);
            for (UINT32 y = 0; y < h; ++y) fwrite(data + static_cast<LONG>(y) * pitch, w * 4, 1, f);
            fclose(f);
            ++saved;
        }
        if (locked2d) buffer2d->Unlock2D(); else buffer->Unlock();
        LOG("extract: %ds -> %ls (%ux%u, ts %.2fs)", seconds, path.c_str(), w, h, ts / 1e7);
    }
    MFShutdown();
    return saved > 0 ? 0 : 1;
}

int runSystemTest() {
    // The adapter the headset would use: the first hardware one (the overlay picks it by the runtime's LUID).
    winrt::com_ptr<IDXGIFactory1> factory;
    winrt::check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())));
    sys::HardwareMonitor hw;
    winrt::com_ptr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, adapter.put()) != DXGI_ERROR_NOT_FOUND; ++i, adapter = nullptr) {
        DXGI_ADAPTER_DESC1 desc{};
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        LOG("system test: adapter %ls (vendor %04x, %.1f GB)", desc.Description, desc.VendorId, desc.DedicatedVideoMemory / 1073741824.0);
        hw.setAdapter(desc.AdapterLuid, desc.Description, desc.DedicatedVideoMemory, desc.VendorId);
        break;
    }
    hw.setGame(GetCurrentProcessId(), L"(this process)");
    sys::BatteryReader batteries;
    hw.setActive(true);
    batteries.setActive(true);
    for (int i = 0; i < 4; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        const auto r = hw.latest();
        LOG("system test: #%llu CPU %ls %.0f%% (%zu threads, busiest %.0f%%) %d MHz %.0f C %.0f W | RAM %.1f / %.1f GB, this %.2f GB",
            static_cast<unsigned long long>(r.version), r.cpu.name.c_str(), r.cpu.load, r.cpu.cores.size(),
            r.cpu.cores.empty() ? -1.0f : *std::max_element(r.cpu.cores.begin(), r.cpu.cores.end()), r.cpu.clockMhz, r.cpu.tempC, r.cpu.powerW,
            r.memory.usedGb,
            r.memory.totalGb, r.memory.gameGb);
        LOG("system test: GPU %ls %.0f%% VRAM %.1f / %.1f GB %.0f C %d MHz %.0f / %.0f W fan %d%%", r.gpu.name.c_str(), r.gpu.load,
            r.gpu.vramUsedGb, r.gpu.vramTotalGb, r.gpu.tempC, r.gpu.clockMhz, r.gpu.powerW, r.gpu.powerLimitW, r.gpu.fanPercent);
    }
    const auto b = batteries.latest();
    LOG("system test: controllers %s: left %s %d%%, right %s %d%%", b.found ? "from Pimax Play" : "unknown",
        b.hands[0].connected ? "on" : "off", b.hands[0].percent, b.hands[1].connected ? "on" : "off", b.hands[1].percent);
    batteries.setActive(false);
    hw.setActive(false);
    return hw.latest().version > 0 ? 0 : 1;
}

int runProbe() {
    pvrEnvHandle env = nullptr;
    pvrResult r = pvr_initialise(&env);
    LOG("probe: pvr_initialise -> %d", r);
    if (r != pvr_success) return 1;
    LOG("probe: client version %s", pvr_getVersionString(env));

    pvrSessionHandle session = nullptr;
    r = pvr_createSession(env, &session);
    LOG("probe: pvr_createSession -> %d", r);
    if (r == pvr_success) {
        pvrHmdInfo hmd{};
        if (pvr_getHmdInfo(session, &hmd) == pvr_success) {
            LOG("probe: HMD %s / %s %dx%d", hmd.ProductName, hmd.Manufacturer, hmd.Resolution.w, hmd.Resolution.h);
        }
        pvrHmdStatus st{};
        if (pvr_getHmdStatus(session, &st) == pvr_success) {
            LOG("probe: status ready=%d present=%d mounted=%d visible=%d", st.ServiceReady, st.HmdPresent, st.HmdMounted,
                st.IsVisible);
        }
        pvrDisplayInfo di{};
        if (pvr_getEyeDisplayInfo(session, pvrEye_Left, &di) == pvr_success) {
            LOG("probe: display %dx%d @ %.1f Hz", di.width, di.height, di.refresh_rate);
        }
        pvrPerfStats ps{};
        if (pvr_getPerfStats(session, &ps) == pvr_success) LOG("probe: visible pid %u", ps.VisibleProcessId);
        for (const char* key : {"launcher_default_mode", "enable_pvr_home", "active_client_pid", "overlay_pid",
                                "display_blank", "screen_off_timeout_second", "standby_timeout_min"}) {
            LOG("probe: int config %s = %d", key, pvr_getIntConfig(session, key, -12345));
        }
        LOG("probe: client_fps = int %d / float %.2f", pvr_getIntConfig(session, "client_fps", -12345),
            pvr_getFloatConfig(session, "client_fps", -12345.0f));
        // What pi_server measures for the System widgets (Pimax's own overlay reads the same keys).
        for (const char* key : {"gpu_utilization", "cpu_usage", "asw_active", "asw_available", "asw_overloaded", "refresh_rate"}) {
            LOG("probe: config %s = int %d / float %.3f", key, pvr_getIntConfig(session, key, -12345),
                pvr_getFloatConfig(session, key, -12345.0f));
        }
        if (pvr_getPerfStats(session, &ps) == pvr_success) {
            LOG("probe: perf stats count %d, ass available %d", ps.FrameStatsCount, ps.AssIsAvailable);
            if (ps.FrameStatsCount > 0) {
                const auto& f = ps.FrameStats[0];
                LOG("probe: perf app frame %lld dropped %d stale %d latency %.4f gpu %.4f, compositor frame %lld dropped %d "
                    "gpu %.4f, smart smoothing %d presented %d failed %d",
                    f.AppFrameIndex, f.AppDroppedFrameCount, f.AppStaleFrameCount, f.AppMotionToPhotonLatency, f.AppGpuElapsedTime,
                    f.CompositorFrameIndex, f.CompositorDroppedFrameCount, f.CompositorGpuElapsedTime, f.AssIsActive,
                    f.AssPresentedFrameCount, f.AssFailedFrameCount);
            }
        }
        for (const auto prop : {pvrTrackedDeviceProp_Audio_PlaybackDeviceId_String, pvrTrackedDeviceProp_Audio_RecordingDeviceId_String}) {
            char buf[512] = {};
            const int n = pvr_getTrackedDeviceStringProperty(session, pvrTrackedDevice_HMD, prop, buf, sizeof buf);
            LOG("probe: audio prop %d -> %d '%s'", static_cast<int>(prop), n, buf);
        }
        // Tracking and controllers (hold them where they're tracked while this runs).
        LOG("probe: enable_lighthouse_tracking = %d, tracking style %d (1 IMU, 2 Lighthouse, 3 inside-out)",
            pvr_getIntConfig(session, "enable_lighthouse_tracking", -12345),
            pvr_getTrackedDeviceIntProperty(session, pvrTrackedDevice_HMD, pvrTrackedDeviceProp_Prop_HmdTrackingStyle_Int, -1));
        pvrTrackingState ts{};
        pvrInputState in{};
        const pvrResult tr = pvr_getTrackingState(session, pvr_getTimeSeconds(env), &ts);
        const pvrResult ir = pvr_getInputState(session, &in);
        LOG("probe: tracking -> %d, input -> %d, head flags 0x%x", tr, ir, ts.HeadPose.StatusFlags);
        for (int h = 0; h < 2; ++h) {
            char type[128] = {};
            pvr_getTrackedDeviceStringProperty(session, h == 0 ? pvrTrackedDevice_LeftController : pvrTrackedDevice_RightController,
                                               pvrTrackedDeviceProp_ControllerType_String, type, sizeof type);
            const auto& p = ts.HandPoses[h].ThePose.Position;
            LOG("probe: hand %d type '%s' (%s) flags 0x%x at (%.2f, %.2f, %.2f) buttons 0x%04x trigger %.2f grip %.2f force %.2f "
                "stick (%.2f, %.2f) pad (%.2f, %.2f)",
                h, type, controllerKindName(controllerKindFromType(type)), ts.HandPoses[h].StatusFlags, p.x, p.y, p.z,
                in.HandButtons[h], in.Trigger[h], in.Grip[h], in.GripForce[h], in.JoyStick[h].x, in.JoyStick[h].y, in.TouchPad[h].x,
                in.TouchPad[h].y);
        }
        for (const char* key : {"support_hmd_volume_adjust", "volume", "hmd_volume", "audio_volume", "speaker_volume"}) {
            LOG("probe: config %s = int %d / float %.3f", key, pvr_getIntConfig(session, key, -12345),
                pvr_getFloatConfig(session, key, -12345.0f));
        }
        pvr_destroySession(session);
    }
    pvr_shutdown(env);
    return 0;
}

}  // namespace pd

namespace pd {

// --service-probe: read-only dump of Pimax service values the quality settings and profiles use.
int runServiceProbe(const std::wstring& outFile) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, outFile.c_str(), L"w") != 0 || !f) return 1;
    HMODULE dll = LoadLibraryExW(L"C:\\Program Files\\Pimax\\Runtime\\PiPlayService.dll", nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll) {
        fprintf(f, "cannot load PiPlayService.dll (%lu)\n", GetLastError());
        fclose(f);
        return 1;
    }
    auto init = reinterpret_cast<int (*)()>(GetProcAddress(dll, "PiServiceInit"));
    auto getInt = reinterpret_cast<int (*)(char*, int*)>(GetProcAddress(dll, "PiService_GetIntConfig"));
    auto getFloat = reinterpret_cast<int (*)(char*, float*)>(GetProcAddress(dll, "PiService_GetFloatConfig"));
    auto getAppInt = reinterpret_cast<int (*)(const char*, char*, int*)>(GetProcAddress(dll, "PiService_GetAppIntConfig"));
    auto getAppFloat = reinterpret_cast<int (*)(const char*, char*, float*)>(GetProcAddress(dll, "PiService_GetAppFloatConfig"));
    auto getBuffer = reinterpret_cast<const char* (*)()>(GetProcAddress(dll, "PiService_GetThreadGlobalBuffer"));
    auto profileList = reinterpret_cast<int (*)(int*)>(GetProcAddress(dll, "PiService_ProfileGetList"));
    auto profileCurrent = reinterpret_cast<int (*)(char*, int)>(GetProcAddress(dll, "PiService_ProfileGetCurrent"));
    auto profileDetail = reinterpret_cast<int (*)(const char*, int*)>(GetProcAddress(dll, "PiService_ProfileGetDetail"));
    auto profileStaging = reinterpret_cast<int (*)(const char*, int*)>(GetProcAddress(dll, "PiService_ProfileGetStaging"));
    int r = -1;
    for (int i = 0; i < 5 && (r = init()) != 0; ++i) Sleep(500);
    fprintf(f, "init -> %d\n", r);
    for (const char* k : {"piplay_support_local_dimming", "piplay_equity_local_dimming_trail_status",
                          "piplay_equity_local_dimming_trail_timer", "piplay_support_quadviews",
                          "piplay_support_center_priority_rendering", "runtime_active_pi_openxr", "piplay_screen_brightness",
                          "runtime_asw_available", "piplay_vr_mode"}) {
        char key[128];
        strcpy_s(key, k);
        int v = -12345;
        const int rr = getInt(key, &v);
        fprintf(f, "int %s -> %d = %d\n", k, rr, v);
    }
    {
        char key[] = "piplay_local_dimming_level";
        float v = -1;
        const int rr = getFloat(key, &v);
        fprintf(f, "float %s -> %d = %.3f\n", key, rr, v);
    }
    for (const char* k : {"runtime_enable_openxr_quadviews_fr", "runtime_quadviews_rendering_level",
                          "runtime_enable_foveated_rendering", "runtime_foveated_rendering_level", "runtime_dbg_asw_enable",
                          "piplay_display_quality_level", "runtime_gpu_upscaling_algorithm"}) {
        char key[128];
        strcpy_s(key, k);
        int v = -12345;
        const int rr = getAppInt("global", key, &v);
        fprintf(f, "globalAppInt %s -> %d = %d\n", k, rr, v);
    }
    {
        char key[] = "runtime_pixels_per_display_pixel_rate";
        float v = -1;
        const int rr = getAppFloat("global", key, &v);
        fprintf(f, "globalAppFloat %s -> %d = %.3f\n", key, rr, v);
    }
    // No per-game reads here: reading a game without its own config makes the service copy global.json for it.
    if (profileList && getBuffer) {
        int size = 0;
        const int rr = profileList(&size);
        fprintf(f, "ProfileGetList -> %d size %d: %s\n", rr, size, rr == 0 ? getBuffer() : "");
        char id[128] = {};
        fprintf(f, "ProfileGetCurrent -> %d '%s'\n", profileCurrent(id, sizeof id), id);
        const char* ids[] = {"default", id};
        for (const char* p : ids) {
            size = 0;
            const int d = profileDetail(p, &size);
            fprintf(f, "ProfileGetDetail(%s) -> %d size %d: %.600s\n", p, d, size, d == 0 ? getBuffer() : "");
            size = 0;
            const int s = profileStaging(p, &size);
            fprintf(f, "ProfileGetStaging(%s) -> %d size %d: %.600s\n", p, s, size, s == 0 ? getBuffer() : "");
        }
    } else {
        fprintf(f, "no profile API\n");
    }
    fclose(f);
    return 0;
}

int runInputWatch(const std::wstring& seconds) {
    int duration = _wtoi(seconds.c_str());
    if (duration <= 0) duration = 20;
    InputWatcher watcher;
    watcher.start();
    watcher.setWanted(true, true);
    LOG("watch-input: press keys and buttons for %d s", duration);
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(duration);
    while (std::chrono::steady_clock::now() < end) {
        for (const InputCode& code : watcher.drain()) {
            const std::wstring text = serializeInput(code);
            const bool roundTrip = parseInput(text) == code;
            LOG("watch-input: %ls  [%ls]%s", describeInput(code).c_str(), text.c_str(), roundTrip ? "" : "  (doesn't read back!)");
            std::wprintf(L"%ls  [%ls]\n", describeInput(code).c_str(), text.c_str());
            std::fflush(stdout);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    watcher.stop();
    return 0;
}

}  // namespace pd
