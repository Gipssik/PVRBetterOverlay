#include "diagnostics.h"

#include <d3d11.h>

#include <d3dcompiler.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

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
#include "settingspanel.h"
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

        MonitorCapture capture(winrtDevice, m);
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
        const ControllerModel model = loadControllerModel(device.get(), ctx.get(), hand);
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
    busy.passthroughOn = true;
    busy.record = RecordUiState::Recording;
    busy.recordSeconds = 83;
    busy.shot = ShotUiState::Saved;
    busy.keyboardOpen = true;
    busy.updateBadge = true;
    const std::pair<const wchar_t*, Panel::State> states[] = {{L"panel_idle", idle}, {L"panel_busy", busy}};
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
    ss.distance = 0.26f;
    ss.distanceText = L"1.4 m";
    ss.hover = {SettingsControl::Recenter};
    ss.headsetValid = true;
    ss.volumeValid = true;
    ss.volume = 0.42f;
    ss.volumeText = L"42%";
    ss.volumeNote = L"Pimax (NVIDIA High Definition Audio)";
    ss.brightness = 0.75f;
    ss.brightnessText = L"75";
    ss.quality = 0.35f;
    ss.qualityText = L"85%";
    ss.foveated = true;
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
    ss.updateNotes = {L"What's Changed", L"• Virtual keyboard with latching keys", L"• Updates from GitHub"};
    const std::pair<const wchar_t*, SettingsTab> tabs[] = {
        {L"settings_display", SettingsTab::Display}, {L"settings_headset", SettingsTab::Headset},
        {L"settings_audio", SettingsTab::Audio},     {L"settings_updates", SettingsTab::Updates},
        {L"settings_tips", SettingsTab::Tips}};
    for (const auto& [name, tab] : tabs) {
        ss.tab = tab;
        ID3D11Texture2D* tex = settings.drawPreview(ss);
        saveTextureBmp(device.get(), ctx.get(), tex, {SettingsPanel::kWidth, SettingsPanel::kHeight}, outDir + L"\\" + name + L".bmp");
    }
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

int runGamesList(const std::wstring& outFile) {
    GameLibrary library;
    library.refresh();
    for (int i = 0; i < 300 && library.loading(); ++i) Sleep(100);
    const auto games = library.games();
    library.readHeadsetSettings();  // read-only, like the list
    HeadsetSettings hs;
    for (int i = 0; i < 50 && !(hs = library.headsetSettings()).valid; ++i) Sleep(100);
    FILE* f = nullptr;
    if (_wfopen_s(&f, outFile.c_str(), L"w, ccs=UTF-8") != 0 || !f) return 2;
    fwprintf(f, L"headset settings valid=%d brightness=%d quality=%.2f smartSmoothing=%d foveated=%d\n", hs.valid,
             hs.brightness, hs.renderQuality, hs.smartSmoothing, hs.foveated);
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
        for (const auto prop : {pvrTrackedDeviceProp_Audio_PlaybackDeviceId_String, pvrTrackedDeviceProp_Audio_RecordingDeviceId_String}) {
            char buf[512] = {};
            const int n = pvr_getTrackedDeviceStringProperty(session, pvrTrackedDevice_HMD, prop, buf, sizeof buf);
            LOG("probe: audio prop %d -> %d '%s'", static_cast<int>(prop), n, buf);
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
