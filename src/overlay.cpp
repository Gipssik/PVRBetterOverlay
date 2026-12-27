#include "overlay.h"

#include <dxgi1_2.h>
#include <share.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include <shellapi.h>
#include <shlobj.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "log.h"
#include "pimaxconfig.h"
#include "windowlist.h"

namespace pd {

namespace {
// How long the screens keep following the head after a runtime recenter, until poses in the new space arrive.
constexpr double kReanchorSeconds = 0.3;
constexpr double kLongPressSeconds = 0.7;  // hold home = recenter (like Pimax); shows the screens outside games
constexpr double kTopologyCheckSeconds = 2.0;
constexpr double kVisibleAppCheckSeconds = 0.5;
constexpr double kSettingsSaveDelay = 1.0;
constexpr double kVolumeHudSeconds = 3.0;  // the volume meter stays this long after the last change
constexpr int kInitRetrySeconds = 120;
constexpr float kEyeLayerDensity = 0.6f;
constexpr float kEnvLayerDensity = 0.5f;
constexpr float kPictureLayerDensity = 0.8f;
constexpr float kContentLayerDensity = 1.0f;  // screens carry text: full resolution while recording
constexpr float kMaxWidthPerDistance = 2.4f;  // keeps the primary screen under ~140 degrees wide
constexpr float kMinPrimaryWidthM = 0.4f;
constexpr int kToolbarId = 0;
constexpr int kSheetId = 1;
constexpr int kKeyboardId = 2;
constexpr double kChoicesSeconds = 20;  // a swiped word can be replaced this long
constexpr double kOfferSeconds = 8;     // "Add word" shows this long
constexpr double kUpdateConfirmSeconds = 20;  // a freshly updated version that runs this long is kept
constexpr float kMinDistanceM = 0.5f, kMaxDistanceM = 4.0f;
constexpr float kMinQuality = 0.5f, kMaxQuality = 2.0f;  // render scale sliders (pixels per display pixel)
constexpr double kIdleSampleSeconds = 0.1;
constexpr double kIdleConfigReadSeconds = 10.0;  // picks up Pimax Play changes to the timeout
constexpr int kDefaultScreenOffSeconds = 120;     // Pimax's default screen_off_timeout_second
constexpr double kFpsSampleSeconds = 0.5;         // System widgets: frame rate and Smart Smoothing reads
constexpr double kGpuLoadReadSeconds = 1.0;       // pi_server's GPU load (for GPUs without NVML)
constexpr double kHeadsetRefreshSeconds = 30.0;   // Pimax settings for the Headset widget

pvrPosef toPvr(const Pose& p) {
    pvrPosef out{};
    out.Orientation = {p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
    out.Position = {p.position.x, p.position.y, p.position.z};
    return out;
}

Pose fromPvr(const pvrPosef& p) {
    return {{p.Orientation.x, p.Orientation.y, p.Orientation.z, p.Orientation.w},
            {p.Position.x, p.Position.y, p.Position.z}};
}

// Rate-limits repeated errors from the frame loop so a persistent failure doesn't flood the log.
bool shouldLog(int& counter) { return ++counter <= 5 || counter % 900 == 0; }
}  // namespace

Overlay::Overlay() {
    m_settingsPath = appDataDir() + L"\\settings.ini";
    m_settings = Settings::load(m_settingsPath);
    m_swipeTyper.setStore(appDataDir() + L"\\swipe_words.txt");
    m_settings.save(m_settingsPath);  // write defaults so the file is discoverable and editable
    m_pointer.configure(m_settings.pointerPitchDeg, m_settings.pointerSmoothing);
    m_pointer.setBeforeInputHandler([this](const HandRay& ray) { beforePointerInput(ray); });
}

Overlay::~Overlay() {
    m_pointer.releaseAll();
    m_keys.releaseAll();
    if (m_roomSetupProcess) CloseHandle(m_roomSetupProcess);
    m_eyeLayer.shutdown();
    m_envLayer.shutdown();
    m_pictureLayer.shutdown();
    m_contentLayer.shutdown();
    m_panel.shutdown();
    m_gamesPanel.shutdown();
    m_settingsPanel.shutdown();
    m_pickerPanel.shutdown();
    m_keyboardPanel.shutdown();
    m_system.shutdown();
    m_batteries.setActive(false);
    m_widgetsPanel.shutdown();
    m_widgets.shutdown();
    m_widgetGroup.eye.shutdown();
    m_windowsPanel.shutdown();
    m_windows.shutdown();
    m_notice.shutdown();
    m_windowGroup.eye.shutdown();
    m_captureWatch.stop();
    m_inputs.stop();
    m_hud.shutdown();
    m_hudGroup.eye.shutdown();
    destroyScreens();
    if (m_session) pvr_destroySession(m_session);
    if (m_env) pvr_shutdown(m_env);
}

bool Overlay::initialize() {
    pvrResult r = pvr_failed;
    for (int attempt = 0; attempt < kInitRetrySeconds; ++attempt) {
        r = pvr_initialise(&m_env);
        if (r == pvr_success) break;
        if (attempt < 3 || attempt % 10 == 0) LOG("pvr_initialise failed (%d), retrying", r);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    if (r != pvr_success) return false;
    LOG("PVR client version %s", pvr_getVersionString(m_env));

    for (int attempt = 0; attempt < kInitRetrySeconds; ++attempt) {
        r = pvr_createSession(m_env, &m_session);
        if (r == pvr_success) break;
        if (attempt < 3 || attempt % 10 == 0) LOG("pvr_createSession failed (%d), retrying", r);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    if (r != pvr_success) return false;

    pvrHmdInfo hmd{};
    if (pvr_getHmdInfo(m_session, &hmd) == pvr_success) {
        LOG("HMD: %s (%s) %dx%d fw %d.%d", hmd.ProductName, hmd.Manufacturer, hmd.Resolution.w, hmd.Resolution.h,
            hmd.FirmwareMajor, hmd.FirmwareMinor);
        m_hmdName.assign(hmd.ProductName, hmd.ProductName + strnlen(hmd.ProductName, sizeof hmd.ProductName));
    }

    // Hands-free mode reads the headset's buttons; what the runtime says it has, for the log.
    m_volumeInHeadset = pvr_getIntConfig(m_session, "support_hmd_volume_adjust", 0) == 1;
    LOG("headset buttons: hmd_buttons_capacity %d, hmd_buttons %d, volume %s",
        pvr_getIntConfig(m_session, "hmd_buttons_capacity", -1), pvr_getIntConfig(m_session, "hmd_buttons", -1),
        m_volumeInHeadset ? "in the headset (its buttons turn it)" : "the Windows device's (the volume buttons turn it here)");
    m_inputs.start();
    updateInputWanted();

    checkTrackingStyle(pvr_getTimeSeconds(m_env));

    // The runtime doesn't report display_blank back (reads -1), so after a restart while the screen was
    // off (deploy, crash) nothing would ever switch it on again. Start from a known state: on. The idle
    // timer turns it off again if the headset isn't moving.
    LOG("idle: display_blank=1 at startup -> %d", pvr_setIntConfig(m_session, "display_blank", 1));

    if (!createDevice()) return false;
    rebuildScreens(enumerateMonitors());
    // Lasers are thin and soft-edged, so a reduced eye-buffer resolution is plenty.
    m_eyeLayerOk = m_eyeLayer.initialize(m_env, m_session, m_device.get(), m_context.get(), kEyeLayerDensity, "pointer");
    if (!m_eyeLayerOk) LOG("pointer layer unavailable; continuing without lasers");
    const ControllerKind forced = controllerKindFromSetting(winrt::to_string(m_settings.controllerType));
    for (int h = 0; h < 2; ++h) {
        // Inside-out tracking only knows Pimax's own controllers.
        const ControllerKind kind = forced == ControllerKind::Unknown && !m_lighthouse ? ControllerKind::Crystal : forced;
        setControllerKind(h, kind);
        // The Crystal model until the runtime says what the hand holds.
        if (kind == ControllerKind::Unknown) {
            m_controllers[h] = loadControllerModel(m_device.get(), m_context.get(), ControllerKind::Unknown, h);
        }
    }
    // The environment is smooth gradients, so it can be rendered at an even lower density.
    m_envLayerOk = m_envLayer.initialize(m_env, m_session, m_device.get(), m_context.get(), kEnvLayerDensity, "environment");
    if (!m_envLayerOk) LOG("environment layer unavailable; Pimax's background will show instead");
    if (wantPicture()) m_background.load(m_settings.background);
    try {
        m_panelOk = m_panel.initialize(m_session, m_device.get(), m_context.get());
        m_gamesPanelOk = m_gamesPanel.initialize(m_session, m_device.get(), m_context.get());
        m_settingsPanelOk = m_settingsPanel.initialize(m_session, m_device.get(), m_context.get());
        m_pickerPanelOk = m_pickerPanel.initialize(m_session, m_device.get(), m_context.get());
        m_hudOk = m_hud.initialize(m_session, m_device.get(), m_context.get());
        m_keyboardPanelOk = m_keyboardPanel.initialize(m_session, m_device.get(), m_context.get());
        m_widgetsPanelOk = m_widgetsPanel.initialize(m_session, m_device.get(), m_context.get());
        m_widgetsOk = m_widgets.initialize(m_session, m_device.get(), m_context.get());
        updateInputWanted();  // the plugins' shortcuts too
        m_widgetsPanel.setThumbnailPainter([this](const std::string& key, widgets::Canvas& cv) { m_widgets.paintThumbnail(key, cv); });
        m_windowsPanelOk = m_windowsPanel.initialize(m_session, m_device.get(), m_context.get());
        m_noticeOk = m_notice.initialize(m_session, m_device.get(), m_context.get());
        m_windowsOk = m_windows.initialize(m_session, m_device.get(), m_context.get(), m_winrtDevice, m_settings.srgb);
    } catch (const winrt::hresult_error& e) {
        LOG("panel init failed 0x%08lx", static_cast<unsigned long>(e.code()));
    }
    m_captureWatch.start();
    return true;
}

bool Overlay::createDevice() {
    // The swapchains must live on the GPU driving the headset.
    pvrDisplayInfo display{};
    LUID luid{};
    const bool haveLuid = pvr_getEyeDisplayInfo(m_session, pvrEye_Left, &display) == pvr_success;
    if (haveLuid) std::memcpy(&luid, display.luid.Reserved, sizeof luid);

    winrt::com_ptr<IDXGIFactory1> factory;
    winrt::check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())));
    winrt::com_ptr<IDXGIAdapter1> adapter;
    for (UINT i = 0; haveLuid; ++i) {
        winrt::com_ptr<IDXGIAdapter1> candidate;
        if (factory->EnumAdapters1(i, candidate.put()) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_ADAPTER_DESC1 desc{};
        candidate->GetDesc1(&desc);
        if (desc.AdapterLuid.LowPart == luid.LowPart && desc.AdapterLuid.HighPart == luid.HighPart) {
            adapter = candidate;
            LOG("using headset adapter: %ls", desc.Description);
            m_system.setAdapter(desc.AdapterLuid, desc.Description, desc.DedicatedVideoMemory, desc.VendorId);
            break;
        }
    }
    if (!adapter) LOG("headset adapter not found by LUID, using default adapter");

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    const HRESULT hr = D3D11CreateDevice(adapter.get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                                         nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, ARRAYSIZE(levels),
                                         D3D11_SDK_VERSION, m_device.put(), nullptr, m_context.put());
    if (FAILED(hr)) {
        LOG("D3D11CreateDevice failed 0x%08lx", hr);
        return false;
    }
    // Capture frames arrive on a thread pool (free-threaded frame pool).
    m_device.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
    m_winrtDevice = makeWinrtDevice(m_device.get());
    return true;
}

void Overlay::destroyScreens() {
    for (auto& s : m_screens) {
        s.capture.reset();
        s.buffers.clear();
        if (s.chain) pvr_destroyTextureSwapChain(m_session, s.chain);
    }
    m_screens.clear();
}

void Overlay::rebuildScreens(std::vector<MonitorInfo> monitors) {
    destroyScreens();
    LOG("building %zu screen(s)", monitors.size());
    for (auto& m : monitors) {
        Screen s;
        s.info = m;
        s.width = m.rect.width();
        s.height = m.rect.height();
        LOG("  %ls  %ldx%ld at (%ld,%ld)%s", m.device.c_str(), m.rect.width(), m.rect.height(), m.rect.left, m.rect.top,
            m.rect.primary ? "  [primary]" : "");

        pvrTextureSwapChainDesc desc{};
        desc.Type = pvrTexture_2D;
        desc.Format = m_settings.srgb ? PVR_FORMAT_B8G8R8A8_UNORM_SRGB : PVR_FORMAT_B8G8R8A8_UNORM;
        desc.ArraySize = 1;
        desc.Width = s.width;
        desc.Height = s.height;
        desc.MipLevels = 1;
        desc.SampleCount = 1;
        desc.StaticImage = pvrFalse;
        desc.MiscFlags = pvrTextureMisc_DX_Typeless;  // lets us CopyResource from the UNORM capture texture
        desc.BindFlags = pvrTextureBind_None;
        pvrResult r = pvr_createTextureSwapChainDX(m_session, m_device.get(), &desc, &s.chain);
        if (r != pvr_success) {
            LOG("  swapchain creation failed (%d), skipping this monitor", r);
            continue;
        }
        int length = 0;
        pvr_getTextureSwapChainLength(m_session, s.chain, &length);
        for (int i = 0; i < length; ++i) {
            winrt::com_ptr<ID3D11Texture2D> tex;
            pvr_getTextureSwapChainBufferDX(m_session, s.chain, i, IID_PPV_ARGS(tex.put()));
            s.buffers.push_back(tex);
        }

        try {
            s.capture = std::make_unique<GraphicsCapture>(m_winrtDevice, m);
        } catch (const winrt::hresult_error& e) {
            LOG("  capture failed 0x%08lx: %ls", static_cast<unsigned long>(e.code()), e.message().c_str());
            pvr_destroyTextureSwapChain(m_session, s.chain);
            continue;
        }
        m_screens.push_back(std::move(s));
    }
}

bool Overlay::monitorsChanged(const std::vector<MonitorInfo>& now) const {
    if (now.size() != m_screens.size()) return true;
    for (size_t i = 0; i < now.size(); ++i) {
        if (!(now[i].rect == m_screens[i].info.rect) || now[i].device != m_screens[i].info.device) return true;
    }
    return false;
}

void Overlay::copyFreshFrames() {
    for (auto& s : m_screens) {
        winrt::com_ptr<ID3D11Texture2D> src;
        SIZE content{};
        if (!s.capture->takeFresh(src, content)) continue;

        int index = 0;
        if (pvr_getTextureSwapChainCurrentIndex(m_session, s.chain, &index) != pvr_success ||
            index < 0 || index >= static_cast<int>(s.buffers.size())) {
            continue;
        }
        const D3D11_BOX box{0, 0, 0, static_cast<UINT>(std::min<LONG>(content.cx, s.width)),
                            static_cast<UINT>(std::min<LONG>(content.cy, s.height)), 1};
        m_context->CopySubresourceRegion(s.buffers[index].get(), 0, 0, 0, 0, src.get(), 0, &box);
        pvr_commitTextureSwapChain(m_session, s.chain);
        s.hasImage = true;
        s.lastIndex = index;
        s.mipDirty = true;
    }
}

void Overlay::updateMipCopies() {
    for (auto& s : m_screens) {
        if (!s.hasImage || !s.mipDirty || s.lastIndex < 0) continue;
        if (!s.mipTex) {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = s.width;
            td.Height = s.height;
            td.MipLevels = 0;  // full chain: screens are minified a lot in the eye buffer
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            if (FAILED(m_device->CreateTexture2D(&td, nullptr, s.mipTex.put())) ||
                FAILED(m_device->CreateShaderResourceView(s.mipTex.get(), nullptr, s.mipSrv.put()))) {
                LOG("record mode: cannot create screen texture for %ls", s.info.device.c_str());
                s.mipTex = nullptr;
                s.mipSrv = nullptr;
                continue;
            }
        }
        // The swapchain buffers are typeless BGRA, the same format family, so a direct copy works.
        m_context->CopySubresourceRegion(s.mipTex.get(), 0, 0, 0, 0, s.buffers[s.lastIndex].get(), 0, nullptr);
        m_context->GenerateMips(s.mipSrv.get());
        s.mipDirty = false;
    }
}

bool Overlay::ensureContentLayer() {
    if (!m_contentLayerTried) {
        // Created on first use: full-resolution stereo buffers are big and most sessions never record.
        m_contentLayerTried = true;
        m_contentLayerOk =
            m_contentLayer.initialize(m_env, m_session, m_device.get(), m_context.get(), kContentLayerDensity, "content");
        if (!m_contentLayerOk) LOG("content layer unavailable; recordings will show Pimax's quad misplacement");
    }
    return m_contentLayerOk;
}

void Overlay::recenter(const pvrPosef& head) {
    const Pose h = fromPvr(head);
    m_anchor.orientation = quatFromYaw(yawOf(h.orientation));  // keep screens upright
    m_anchor.position = h.position;
    m_anchorValid = true;
    m_screensAnchor = m_anchor;
    m_anchorHadPosition = m_headPositionTracked;
    LOG("recentered at (%.2f, %.2f, %.2f) yaw %.1f deg", h.position.x, h.position.y, h.position.z,
        yawOf(h.orientation) * 180.0f / kPi);
}

// Recenters everything: the game, SteamVR and us. The runtime leaves the home button to the overlay app, so
// nobody else does it. This is the request Pimax's own overlay sends; pvr_recenterTrackingOrigin would only
// recenter our own session.
void Overlay::recenterRuntime(const pvrPosef& head, double now) {
    recenter(head);
    if (pvr_getIntConfig(m_session, "disable_recenter", 0) == 1) {
        LOG("runtime recenter is disabled (disable_recenter); only the overlay recentered");
        return;
    }
    const pvrResult r = pvr_setIntConfig(m_session, "recenter", 1);
    LOG("runtime recenter -> %d", r);
    // It moves the tracking space under our anchor too: the frame loop anchors again in the new one.
    if (r == pvr_success) m_reanchorUntil = now + kReanchorSeconds;
}

void Overlay::gameRecentered(const pvrPosef& head) {
    recenter(head);
    if (m_otherAppPid == 0) return;
    Pose& game = m_gamePoses[m_otherAppPid];
    game = gamePoseAfterRecenter(game, fromPvr(head), m_gameRecenterMath);
    LOG("the game recentered itself: cockpit at (%.3f, %.3f, %.3f) yaw %.1f deg", game.position.x, game.position.y,
        game.position.z, yawOf(game.orientation) * 180.0f / kPi);
}

void Overlay::setVisible(bool visible, const char* reason) {
    if (m_visible == visible) return;
    m_visible = visible;
    if (visible && m_settings.screensToView && m_anchorValid && m_lastHeadValid) {
        // Only the screens (and the toolbar and sheets with them) come to where you look; the rest stays.
        m_screensAnchor.orientation = quatFromYaw(yawOf(m_lastHead.orientation));
        m_screensAnchor.position = m_lastHead.position;
    }
    if (!visible) {
        stopShortcutCapture();
        m_pointer.releaseAll();
        m_keys.releaseAll();  // nothing stays held in Windows while the overlay is away
        for (auto& swipe : m_swipe) swipe.cancel();
        forgetTyped();
        returnFocusToGame();
    }
    LOG("screens %s (%s)", visible ? "shown" : "hidden", reason);
    // The frame loop notices if this changes what the runtime should composite and publishes it.
}

// The environment steps aside for passthrough so the camera view shows behind the screens.
void Overlay::showPicture(bool on) {
    m_settings.backgroundOn = on;
    m_settings.environment = true;  // picking a background means wanting to see it
    if (!on) m_background.unload();
    else if (!m_settings.background.empty()) m_background.load(m_settings.background);
}

// The toolbar's clock: as set, else as Windows shows the time.
bool Overlay::clock12() const {
    if (m_settings.clock == L"12") return true;
    if (m_settings.clock == L"24") return false;
    static const bool windows12 = [] {
        wchar_t format[80] = {};  // "h:mm tt" or "HH:mm"
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTTIME, format, 80);
        return wcschr(format, L'h') != nullptr && wcschr(format, L'H') == nullptr;
    }();
    return windows12;
}

bool Overlay::wantEnvironment() const {
    return m_settings.environment && m_envLayerOk && m_otherAppPid == 0 && !m_passthroughOn;
}

void Overlay::pollPassthrough(double now) {
    if (now < m_nextPassthroughPoll) return;
    m_nextPassthroughPoll = now + 0.5;
    const int support = pvr_getIntConfig(m_session, "support_vst", -1);
    const int show = pvr_getIntConfig(m_session, "show_vst", -1);
    const int layer = pvr_getIntConfig(m_session, "vst_layer_exist", -1);
    if (support != m_vstSupport || show != m_vstShow || layer != m_vstLayer) {
        LOG("passthrough: support_vst=%d show_vst=%d vst_layer_exist=%d", support, show, layer);
        m_vstSupport = support;
        m_vstShow = show;
        m_vstLayer = layer;
    }
    // Prefer the runtime's own state; fall back to what we last asked for if it can't be read.
    if (show >= 0) {
        m_passthroughOn = show == 1;
    } else if (layer >= 0) {
        m_passthroughOn = layer == 1;
    }
}

void Overlay::launchRoomSetup() {
    // Pimax's room/boundary/floor setup app, launched exactly like Pimax Play's "VST Room Setup".
    // Its first screen offers Quick mode (posture, size, touch the floor: the same flow as Pimax overlay's
    // built-in "Quick room setting") and Custom mode (draw the boundary).
    // It runs as a VR app, so the overlay steps aside while it's open and comes back when it exits.
    if (m_roomSetupProcess) {
        if (WaitForSingleObject(m_roomSetupProcess, 0) == WAIT_TIMEOUT) {
            LOG("room setup: already running");
            return;
        }
        CloseHandle(m_roomSetupProcess);
        m_roomSetupProcess = nullptr;
    }
    wchar_t installDir[MAX_PATH] = L"C:\\Program Files\\Pimax";
    DWORD size = sizeof installDir;
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Pimax", L"InstallPath", RRF_RT_REG_SZ, nullptr, installDir, &size);
    const std::wstring dir = std::wstring(installDir) + L"\\PVRGuardian";
    const std::wstring exe = dir + L"\\PVRGuardian.exe";
    std::wstring cmd = L"\"" + exe +
                       L"\" -screen-fullscreen 0 -screen-height 800 -screen-width 600 -hideWindow -silent-crashes";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
        LOG("room setup: cannot start %ls (error %lu)", exe.c_str(), GetLastError());
        return;
    }
    CloseHandle(pi.hThread);
    m_roomSetupProcess = pi.hProcess;
    LOG("room setup: started PVRGuardian (pid %lu)", pi.dwProcessId);
}

void Overlay::togglePassthrough() {
    // Same command Pimax's overlay sends. Alternate the value: the client drops repeated identical values.
    m_vstToggleValue = 1 - m_vstToggleValue;
    const pvrResult r = pvr_setIntConfig(m_session, "toggle_vst", m_vstToggleValue);
    m_passthroughOn = !m_passthroughOn;  // optimistic; pollPassthrough corrects it from the runtime
    m_nextPassthroughPoll = 0;
    LOG("passthrough: toggle_vst=%d -> %d (now %s)", m_vstToggleValue, r, m_passthroughOn ? "on" : "off");
}

// Whether the runtime should composite our layers at all: while the screens are shown, while they're
// hidden but no game is running, so our environment (or the passthrough view) replaces Pimax's space
// background, and whenever widgets or pinned windows show over the game.
bool Overlay::wantComposited() const {
    return m_visible || wantEnvironment() || wantPassthroughLayer() ||
           (m_widgetsOk && !m_widgetsHidden && m_widgets.wantComposited()) ||
           (m_windowsOk && !m_pinnedHidden && m_windows.wantComposited()) || m_frameNow < m_volumeHudUntil;
}

// What the System widgets show. Read only while one of them is switched on and the headset is awake (so the
// numbers and the frame rate history are there the moment the screens hide): the frame rate and Smart
// Smoothing from pi_server a couple of times a second (the same keys Pimax's own overlay reads), its GPU load
// once a second, Pimax's settings every half minute. Hardware has a thread of its own. Nothing here asks the
// runtime for controller data: that stalls tracking (see system/pimaxplay.h).
void Overlay::updateSystem(double now) {
    if (!m_widgetsOk) return;
    const bool awake = !m_idle.screenOff();
    auto shown = [&](const char* id) { return awake && m_widgets.systemWidgetEnabled(id); };
    const bool hardware = shown("gpu") || shown("cpu") || shown("power") || shown("memory") || shown("summary");
    const bool headset = shown("headset");
    const bool frames = hardware || headset || shown("fps") || shown("frametime") || shown("stability");
    m_system.setHardwareActive(hardware);

    // Sessions: since the headset woke from idle, and since the game in front came to the front.
    if (m_sessionStart < 0 && !m_idle.screenOff()) m_sessionStart = now;
    if (m_otherAppPid != m_sessionGamePid) {
        m_sessionGamePid = m_otherAppPid;
        m_gameStart = m_otherAppPid ? now : -1;
    }
    m_system.setGame(m_otherAppPid, m_otherAppPid ? m_gameName : std::wstring());
    m_system.setSession(m_sessionStart >= 0 ? now - m_sessionStart : -1, m_gameStart >= 0 ? now - m_gameStart : -1);

    if (hardware && now >= m_nextGpuLoadRead) {
        m_nextGpuLoadRead = now + kGpuLoadReadSeconds;
        const int load = pvr_getIntConfig(m_session, "gpu_utilization", -1);
        m_system.setRuntimeGpuLoad(load >= 0 && load <= 100 ? static_cast<float>(load) : -1.0f);
    }
    if (headset) {
        // Pimax EVO can change these meanwhile; the Settings sheet refreshes them itself while it's open.
        if (now >= m_nextHeadsetRefresh && m_sheet != Sheet::Settings) {
            m_nextHeadsetRefresh = now + kHeadsetRefreshSeconds;
            m_quality.refresh();
        }
        m_system.setHeadset(headsetStats());
    }

    if (!frames || now < m_nextFpsSample) return;
    m_nextFpsSample = now + kFpsSampleSeconds;
    if (now >= m_nextRefreshRead) {
        // The headset's refresh rate can change with Pimax's settings (72 / 90 / 120 Hz...).
        m_nextRefreshRead = now + 5.0;
        pvrDisplayInfo display{};
        if (pvr_getEyeDisplayInfo(m_session, pvrEye_Left, &display) == pvr_success) m_refreshHz = display.refresh_rate;
    }
    // What pi_server reports for the app in front (Pimax's own overlay showed this as its FPS counter), else
    // how fast our own frame loop runs. (pvrPerfStats has no frames for the overlay's session.)
    float client = pvr_getFloatConfig(m_session, "client_fps", -1.0f);
    if (client <= 0) client = std::max(client, static_cast<float>(pvr_getIntConfig(m_session, "client_fps", -1)));
    m_loopFrames.add(now, m_loopFrameCount);
    const auto loop = m_loopFrames.rate();
    const int smoothing = pvr_getIntConfig(m_session, "asw_active", -1);
    const int smoothingAvailable = pvr_getIntConfig(m_session, "asw_available", -1);

    double fps = -1;
    const char* source = "none";
    if (client > 0) {
        fps = client;
        source = "client_fps";
    } else if (loop && *loop > 0) {
        fps = *loop;
        source = "frame loop";
    }
    if (now >= m_nextFpsLog) {
        m_nextFpsLog = now + 10.0;
        LOG("fps: %.1f from %s (client_fps %.1f, loop %.1f, refresh %.0f Hz, smart smoothing %d/%d, game %u)", fps, source, client,
            loop.value_or(-1), m_refreshHz, smoothing, smoothingAvailable, m_otherAppPid);
    }
    m_system.addFps(now, static_cast<float>(fps), m_refreshHz, smoothing == 1, smoothingAvailable == 1, m_otherAppPid != 0);
}

sys::HeadsetStats Overlay::headsetStats() const {
    sys::HeadsetStats h;
    h.model = m_hmdName;
    h.refreshHz = m_refreshHz;
    const QualityState q = m_quality.state();
    h.loaded = q.loaded && q.valid;
    if (!h.loaded) return h;
    auto label = [](const std::vector<pimax::Option>& options, int value) -> std::wstring {
        for (const auto& o : options) {
            if (o.value == value) return o.label;
        }
        return L"Custom";
    };
    h.profile = q.profilesAvailable ? q.currentTitle() : L"";
    h.render = q.renderLevel == -1 ? std::wstring(L"Auto") : std::to_wstring(std::lround(q.renderRate * 100)) + L"%";
    h.quadViews = q.quadSupported ? label(pimax::quadViewsOptions(), q.quadLevel) : L"Not supported";
    h.centerRendering = q.centerSupported ? label(pimax::centerRenderingOptions(), q.centerLevel) : L"Not supported";
    h.smartSmoothingOn = q.smartSmoothing;
    return h;
}

// pi_vst.exe only draws the camera view while some client submits a VST layer (the runtime reports it as
// vst_layer_exist); Pimax's overlay does that, so we do too. Over a game only while the screens are shown:
// the layer covers the game, so hiding the overlay (home) brings the game back; showing it again brings
// the room back, as long as passthrough is still switched on.
bool Overlay::wantPassthroughLayer() const { return m_passthroughOn && (m_otherAppPid == 0 || m_visible); }

void Overlay::publishVisibility(bool force) {
    // pi_server only composites the overlay process's layers while "show_overlay" is set; Pimax's own
    // overlay toggles it the same way. Repeating the same value is ignored, and the runtime resets it
    // behind our back (e.g. when the headset is put on), so `force` sends the opposite value first.
    const int want = wantComposited() ? 1 : 0;
    if (force) pvr_setIntConfig(m_session, "show_overlay", 1 - want);
    const pvrResult r = pvr_setIntConfig(m_session, "show_overlay", want);
    m_publishedComposited = want;
    LOG("set show_overlay=%d%s -> %d", want, force ? " (forced)" : "", r);
}

void Overlay::handleSystemButton(const pvrInputState& input, const pvrTrackingState& tracking, double now) {
    for (int h = 0; h < 2; ++h) {
        const bool down = (input.HandButtons[h] & pvrButton_System) != 0;
        if (down && !m_systemDown[h]) {
            m_systemDownAt[h] = now;
            m_systemLongFired[h] = false;
        }
        if (down && !m_systemLongFired[h] && now - m_systemDownAt[h] >= kLongPressSeconds) {
            m_systemLongFired[h] = true;
            recenterRuntime(tracking.HeadPose.ThePose, now);
            // In a game, holding home is for recentering the game: keep the overlay out of the way.
            if (m_otherAppPid == 0) setVisible(true, "home held");
        }
        if (!down && m_systemDown[h] && !m_systemLongFired[h]) {
            setVisible(!m_visible, "home pressed");
        }
        m_systemDown[h] = down;
    }
}

void Overlay::watchVisibleApp(double now) {
    if (now < m_nextVisibleCheck) return;
    m_nextVisibleCheck = now + kVisibleAppCheckSeconds;

    // Two signals for "a game is running"; until both are confirmed against a real game, trust either.
    const uint32_t self = GetCurrentProcessId();
    pvrPerfStats stats{};
    const uint32_t visiblePid = pvr_getPerfStats(m_session, &stats) == pvr_success ? stats.VisibleProcessId : 0;
    const int activePid = pvr_getIntConfig(m_session, "active_client_pid", -1);
    if (visiblePid != m_visiblePid || activePid != m_activeClientPid) {
        LOG("visible pid %u -> %u, active_client_pid %d -> %d (self %u)", m_visiblePid, visiblePid, m_activeClientPid,
            activePid, self);
        m_visiblePid = visiblePid;
        m_activeClientPid = activePid;
    }

    uint32_t other = 0;
    if (visiblePid != 0 && visiblePid != self) other = visiblePid;
    if (activePid > 0 && static_cast<uint32_t>(activePid) != self) other = static_cast<uint32_t>(activePid);
    if (other == m_otherAppPid) return;

    LOG("foreground app: %u -> %u", m_otherAppPid, other);
    const bool gameStarted = m_otherAppPid == 0 && other != 0;
    const bool gameExited = m_otherAppPid != 0 && other == 0;
    m_otherAppPid = other;
    if (gameStarted) {
        // Get out of the way (the runtime hides the overlay anyway; keep our state in sync so the
        // next home press shows it instead of needing two presses).
        setVisible(false, "app started");
    } else if (gameExited) {
        m_focusReturn = nullptr;
        // Bring the desktop back, like Pimax's overlay does. Force it: the runtime may have reset it.
        setVisible(true, "app exited");
        publishVisibility(true);
    }
}

void Overlay::buildPointerVisuals(std::vector<Ribbon>& ribbons, std::vector<Dot>& dots,
                                  std::vector<MeshDraw>& meshes) const {
    for (int h = 0; h < 2 && !m_devHideControllers; ++h) {
        const HandRay& r = m_pointer.ray(h);
        if (!r.tracked) continue;
        if (h == m_pointer.gazeHand()) {
            // Hands-free: a dot where you look (on what it points at, else ahead).
            const Color dot = r.pressed ? Color{0.45f, 0.75f, 1.0f, 0.95f} : Color{0.95f, 0.97f, 1.0f, 0.8f};
            if (r.hit || r.onPanel) {
                const float distance = length(r.point - r.origin);
                dots.push_back({r.point, 0.0035f + 0.0035f * distance, dot});
            } else {
                dots.push_back({r.origin + r.dir * 1.5f, 0.008f, {dot.r, dot.g, dot.b, 0.4f}});
            }
            continue;
        }

        // The real controller model (from Pimax's SteamVR driver), placed like OpenXR games place it.
        const Pose& hand = r.hand;
        const ControllerModel& model = m_controllers[h];
        if (model.mesh.valid()) meshes.push_back({&model.mesh, compose(hand, model.handToModel)});

        // Bright: the hand driving the cursor. Dim: the other hand, or while the mouse has the cursor.
        // On the panel every hand is "driving" it, so show it bright there too.
        const bool driving = (r.active && r.ownsCursor) || r.onPanel;
        Color tip = driving ? Color{0.95f, 0.97f, 1.0f, 0.85f} : Color{0.8f, 0.85f, 0.9f, 0.4f};
        if (r.pressed) tip = {0.45f, 0.75f, 1.0f, 0.95f};

        // Start at the controller's tip (its aim point) when the model is drawn, so the laser leaves the model.
        const Vec3 start = model.mesh.valid() ? compose(hand, model.handToAim).position : r.origin + r.dir * 0.03f;
        Ribbon laser;
        laser.widthM = driving ? 0.004f : 0.003f;
        if (r.hit || r.onPanel) {
            laser.a = start;
            laser.b = r.point;
            laser.colorA = {tip.r, tip.g, tip.b, tip.a * 0.15f};
            laser.colorB = tip;
            const float distance = length(r.point - r.origin);
            dots.push_back({r.point, (r.onPanel ? 0.003f : 0.004f) + 0.003f * distance, tip});
        } else {
            // Short fading stub so you can see where the hand points before reaching a screen.
            laser.a = start;
            laser.b = r.origin + r.dir * 0.35f;
            laser.colorA = {tip.r, tip.g, tip.b, tip.a * 0.5f};
            laser.colorB = {tip.r, tip.g, tip.b, 0.0f};
        }
        ribbons.push_back(laser);
    }
}

void Overlay::applyLayoutAdjust(const LayoutAdjust& adjust, float dt, double now) {
    if (adjust.active()) {
        // Adjusts whichever layout is active (normal or theater).
        setDistance(effectiveLayout().distanceM + adjust.distanceRate * dt * 0.8f, now);
        setPrimaryWidth(effectiveLayout().primaryWidthM * std::exp(adjust.scaleRate * dt * 0.8f), now);
    } else if (m_settingsDirtyAt >= 0 && now - m_settingsDirtyAt > kSettingsSaveDelay) {
        m_settings.save(m_settingsPath);
        m_settingsDirtyAt = -1;
        LOG("layout saved: width %.2fm distance %.2fm", m_settings.layout.primaryWidthM, m_settings.layout.distanceM);
    }
}

void Overlay::pulse(int hand) {
    if (m_gazeActive && hand == m_pointer.gazeHand()) return;  // no controller to buzz
    const auto device = hand == 0 ? pvrTrackedDevice_LeftController : pvrTrackedDevice_RightController;
    pvr_triggerHapticPulse(m_session, device, 0.3f, 0.02f, 0.0f);
}

// ---- Layout: normal vs theater -------------------------------------------------------------------------

LayoutParams Overlay::effectiveLayout() const {
    LayoutParams l = m_settings.layout;
    if (m_theater) {
        l.primaryWidthM = m_settings.theaterWidthM;
        l.distanceM = m_settings.theaterDistanceM;
    }
    return l;
}

bool Overlay::screenShown(size_t index) const {
    // Theater mode keeps only the primary screen.
    return !m_theater || m_screens[index].info.rect.primary;
}

void Overlay::setPrimaryWidth(float widthM, double now) {
    const float distance = effectiveLayout().distanceM;
    const float w = std::clamp(widthM, kMinPrimaryWidthM, distance * kMaxWidthPerDistance);
    (m_theater ? m_settings.theaterWidthM : m_settings.layout.primaryWidthM) = w;
    m_settingsDirtyAt = now;
}

void Overlay::setDistance(float distanceM, double now) {
    (m_theater ? m_settings.theaterDistanceM : m_settings.layout.distanceM) = std::clamp(distanceM, kMinDistanceM, kMaxDistanceM);
    setPrimaryWidth(effectiveLayout().primaryWidthM, now);  // re-clamp the width for the new distance
}

// The size slider is logarithmic so small and huge screens get equal travel.
float Overlay::sizeToSlider() const {
    const auto l = effectiveLayout();
    const float maxW = l.distanceM * kMaxWidthPerDistance;
    return std::clamp(std::log(l.primaryWidthM / kMinPrimaryWidthM) / std::log(maxW / kMinPrimaryWidthM), 0.0f, 1.0f);
}

float Overlay::sliderToSize(float t) const {
    const float maxW = effectiveLayout().distanceM * kMaxWidthPerDistance;
    return kMinPrimaryWidthM * std::pow(maxW / kMinPrimaryWidthM, t);
}

float Overlay::distanceToSlider() const {
    return std::clamp((effectiveLayout().distanceM - kMinDistanceM) / (kMaxDistanceM - kMinDistanceM), 0.0f, 1.0f);
}

void Overlay::setTheater(bool on) {
    if (m_theater == on) return;
    m_theater = on;
    m_pointer.releaseAll();
    LOG("theater mode %s", on ? "on" : "off");
}

// ---- Toolbar and sheet placement ------------------------------------------------------------------------

PanelTarget Overlay::computePanelTarget(const std::vector<QuadPlacement>& placements,
                                        const std::vector<size_t>& shown) const {
    PanelTarget p;
    p.id = kToolbarId;
    p.enabled = m_panelOk;

    // Sit just below the primary screen's bottom edge as seen from the eyes, a bit closer than the screen.
    float primaryDistance = 1.2f, bottomY = -0.45f;
    for (size_t k = 0; k < shown.size() && k < placements.size(); ++k) {
        if (!m_screens[shown[k]].info.rect.primary) continue;
        primaryDistance = std::max(0.3f, -placements[k].pose.position.z);
        bottomY = placements[k].pose.position.y - placements[k].heightM * 0.5f;
    }
    const float distance = std::clamp(primaryDistance * 0.85f, 0.45f, 1.3f);
    p.widthM = 0.35f * distance * Panel::kWidth / 1000.0f;  // constant apparent size and text size
    p.heightM = p.widthM * Panel::kHeight / Panel::kWidth;
    const float y = std::max(bottomY * (distance / primaryDistance) - 0.03f - p.heightM * 0.5f, -0.7f);

    Pose local;
    local.position = {0, y, -distance};
    local.orientation = quatFromAxisAngle({1, 0, 0}, std::atan2(y, distance));  // tilt to face the eyes
    p.pose = compose(m_screensAnchor, local);
    return p;
}

PanelTarget Overlay::placePanel(const PanelTarget& ideal, float dt) {
    // Frozen while any UI press is held: dragging a size/distance slider moves the screens, and if the
    // toolbar (and the sheet stacked on it) followed them, the knob would slide out from under the laser.
    const bool typing = m_keys.anyHeld() || m_swipe[0].active() || m_swipe[1].active();
    if ((m_panelHand >= 0 || m_sheetHand >= 0 || typing) && m_panelPlaced) return m_panelShown;

    // Otherwise glide to where it belongs; snap if it's far off (first frame, recenter across the room).
    if (!m_panelPlaced || length(ideal.pose.position - m_panelShown.pose.position) > 0.5f) {
        m_panelShown = ideal;
    } else {
        const float a = 1.0f - std::exp(-dt * 8.0f);
        auto& s = m_panelShown;
        s.pose.position = s.pose.position + (ideal.pose.position - s.pose.position) * a;
        s.pose.orientation = nlerp(s.pose.orientation, ideal.pose.orientation, a);
        s.widthM += (ideal.widthM - s.widthM) * a;
        s.heightM += (ideal.heightM - s.heightM) * a;
        s.enabled = ideal.enabled;
    }
    m_panelPlaced = true;
    return m_panelShown;
}

std::pair<int, int> Overlay::sheetPixels(Sheet sheet) {
    switch (sheet) {
        case Sheet::Settings: return {SettingsPanel::kWidth, SettingsPanel::kHeight};
        case Sheet::Widgets: return {WidgetsPanel::kWidth, WidgetsPanel::kHeight};
        case Sheet::Windows: return {WindowsPanel::kWidth, WindowsPanel::kHeight};
        case Sheet::Picker: return {PickerPanel::kWidth, PickerPanel::kHeight};
        default: return {GamesPanel::kWidth, GamesPanel::kHeight};
    }
}

PanelTarget Overlay::computeSheetTarget(const PanelTarget& toolbar) const {
    PanelTarget p;
    p.id = kSheetId;
    const bool ok = m_sheetShown == Sheet::Games      ? m_gamesPanelOk
                    : m_sheetShown == Sheet::Widgets ? m_widgetsPanelOk
                    : m_sheetShown == Sheet::Windows ? m_windowsPanelOk
                    : m_sheetShown == Sheet::Picker  ? m_pickerPanelOk
                                                     : m_settingsPanelOk;
    p.enabled = ok && m_sheetShown != Sheet::None && m_sheetAnim > 0.01f;
    if (!p.enabled) return p;

    // Work in the screens' frame, starting from where the toolbar actually is, and stack the sheet on top
    // of it. It slides up (and grows a little) as it opens.
    const Pose toolbarLocal = compose(inverse(m_screensAnchor), toolbar.pose);
    const float distance = -toolbarLocal.position.z;
    const float ease = 1.0f - (1.0f - m_sheetAnim) * (1.0f - m_sheetAnim);
    const float scale = 0.92f + 0.08f * ease;
    // The sheets share the height and the pixel size; Settings is wider (its sidebar).
    const auto [pixelsW, pixelsH] = sheetPixels(m_sheetShown);
    p.heightM = 0.62f * distance * scale * GamesPanel::kHeight / GamesPanel::kWidth;
    p.widthM = p.heightM * pixelsW / pixelsH;
    const float y = toolbarLocal.position.y + toolbar.heightM * 0.5f + 0.025f + p.heightM * 0.5f - (1.0f - ease) * 0.12f;

    Pose local;
    local.position = {toolbarLocal.position.x, y, -distance};
    local.orientation = quatFromAxisAngle({1, 0, 0}, std::atan2(y, distance));
    p.pose = compose(m_screensAnchor, local);
    return p;
}

PanelTarget Overlay::computeKeyboardTarget(const PanelTarget& toolbar) const {
    PanelTarget p;
    p.id = kKeyboardId;
    p.enabled = m_keyboardPanelOk && m_keyboardAnim > 0.01f;
    if (!p.enabled) return p;

    // Below the toolbar, at the same apparent density (so keys and toolbar text match), sliding down
    // into place as it opens. Tilted to face the eyes like the other panels.
    const Pose toolbarLocal = compose(inverse(m_screensAnchor), toolbar.pose);
    const float distance = -toolbarLocal.position.z;
    const float ease = 1.0f - (1.0f - m_keyboardAnim) * (1.0f - m_keyboardAnim);
    p.widthM = 0.35f * distance * KeyboardPanel::kWidth / 1000.0f * (0.92f + 0.08f * ease);
    p.heightM = p.widthM * KeyboardPanel::kHeight / KeyboardPanel::kWidth;
    const float y = toolbarLocal.position.y - toolbar.heightM * 0.5f - 0.02f - p.heightM * 0.5f + (1.0f - ease) * 0.08f;

    Pose local;
    local.position = {toolbarLocal.position.x, y, -distance};
    local.orientation = quatFromAxisAngle({1, 0, 0}, std::atan2(y, distance));
    p.pose = compose(m_screensAnchor, local);
    return p;
}

PanelTarget Overlay::computeNoticeTarget(const PanelTarget& toolbar) const {
    PanelTarget p;
    p.id = -1;  // not interactive
    p.enabled = m_noticeOk && toolbar.enabled && m_frameNow < m_noticeUntil && !m_noticeState.title.empty();
    if (!p.enabled) return p;
    // Just above the toolbar and a little closer, so it shows over an open sheet, at the keyboard's density.
    const Pose toolbarLocal = compose(inverse(m_screensAnchor), toolbar.pose);
    const float distance = -toolbarLocal.position.z - 0.06f;
    p.widthM = 0.35f * distance * NoticePanel::kWidth / 1000.0f;
    p.heightM = p.widthM * NoticePanel::kHeight / NoticePanel::kWidth;
    const float y = toolbarLocal.position.y + toolbar.heightM * 0.5f + 0.015f + p.heightM * 0.5f;
    Pose local;
    local.position = {toolbarLocal.position.x, y, -distance};
    local.orientation = quatFromAxisAngle({1, 0, 0}, std::atan2(y, distance));
    p.pose = compose(m_screensAnchor, local);
    return p;
}

void Overlay::setKeyboardOpen(bool open) {
    if (m_keyboardOpen == open) return;
    m_keyboardOpen = open;
    if (!open) m_keys.releaseAll();
    for (auto& swipe : m_swipe) swipe.cancel();
    forgetTyped();
    m_nextKeyboardLayoutCheck = 0;
    LOG("keyboard %s", open ? "open" : "closed");
}

void Overlay::openSheet(Sheet sheet) {
    if (m_sheet == sheet) return;
    m_sheet = sheet;
    LOG("sheet: %s", sheet == Sheet::Games      ? "games"
                     : sheet == Sheet::Settings ? "settings"
                     : sheet == Sheet::Widgets  ? "widgets"
                     : sheet == Sheet::Windows  ? "windows"
                     : sheet == Sheet::Picker   ? "file picker"
                                                : "closed");
    setQualityView(QualityView::Main);  // a half-typed profile name doesn't survive closing
    stopShortcutCapture();
    setWidgetsView(WidgetsView::Plugins);
    setWindowsView(WindowsView::List);
    m_deletePreset = -1;
    m_removeConfirm = false;
    if (sheet == Sheet::None) return;
    // Switching straight from one sheet to the other swaps the content in place.
    m_sheetShown = sheet;
    m_sheetHand = -1;
    m_sheetPressed = {};
    if (sheet == Sheet::Widgets) {
        m_widgetsScroll = 0;
        m_widgetsMessage.clear();
    } else if (sheet == Sheet::Windows) {
        m_windowsMessage.clear();
        m_windows.refreshOpenWindows();
        m_nextOpenWindowsRefresh = 0;
    } else if (sheet == Sheet::Games) {
        // Refresh on open so newly installed games show up; the list from last time shows meanwhile.
        m_games.refresh();
        m_gamesScroll = 0;
    } else if (sheet == Sheet::Settings) {
        m_quality.refresh();
        m_nextQualityRefresh = 0;
        m_audio.refresh();
        m_nextAudioRefresh = 0;
    }
}

// ---- The background picture's file picker -----------------------------------------------------------------

void Overlay::openPicker() {
    if (!m_pickerPanelOk) return;
    m_pickerPlaceScroll = 0;
    m_browser.refreshPlaces();
    // Where it was last time; read again, since the folder may have changed.
    if (m_browser.folder().empty()) {
        m_browser.openPictures();
        m_pickerReadSince = m_frameNow;
    } else {
        browse(m_browser.folder());
    }
    openSheet(Sheet::Picker);
}

void Overlay::closePicker() {
    setSettingsTab(SettingsTab::Display);
    openSheet(Sheet::Settings);
}

void Overlay::browse(const std::wstring& folder) {
    if (folder.empty()) return;
    m_browser.open(folder);
    m_pickerReadSince = m_frameNow;
}

void Overlay::updatePicker() {
    if (m_browser.poll()) {
        m_pickerSelected = -1;
        m_pickerScroll = 0;
        // A press that began on the old rows would end on another folder's.
        if (m_sheetShown == Sheet::Picker && m_pickerPressed.control == PickerControl::Entry) m_pickerPressed = {};
    }
    m_pickerPlaceScroll = std::clamp(m_pickerPlaceScroll, 0.0f, PickerPanel::maxPlaceScroll(m_browser.places().size()));
}

void Overlay::activatePicker(const PickerHit& hit) {
    const auto& entries = m_browser.listing().entries;
    const auto choose = [&](int index) {
        if (index < 0 || index >= static_cast<int>(entries.size()) || entries[index].folder) return;
        m_background.choose(joinPath(m_browser.listing().folder, entries[index].name));
        closePicker();  // Settings says how it went
    };
    switch (hit.control) {
        case PickerControl::Place:
            if (hit.index >= 0 && hit.index < static_cast<int>(m_browser.places().size())) browse(m_browser.places()[hit.index].path);
            break;
        case PickerControl::Up: browse(parentFolder(m_browser.folder())); break;
        case PickerControl::Entry:
            if (hit.index < 0 || hit.index >= static_cast<int>(entries.size())) break;
            if (entries[hit.index].folder) browse(joinPath(m_browser.listing().folder, entries[hit.index].name));
            else if (hit.index == m_pickerSelected) choose(hit.index);
            else m_pickerSelected = hit.index;
            break;
        case PickerControl::Open: choose(m_pickerSelected); break;
        case PickerControl::Cancel: closePicker(); break;
        case PickerControl::None: break;
    }
}

PickerPanel::State Overlay::pickerState() const {
    constexpr double kSlowSeconds = 0.3;  // most folders are read before "Reading..." could be
    PickerPanel::State s;
    s.version = m_browser.version();
    s.folder = m_browser.folder();
    s.loading = m_browser.loading();
    s.slow = s.loading && m_frameNow - m_pickerReadSince > kSlowSeconds;
    s.selected = m_pickerSelected;
    s.scroll = m_pickerScroll;
    s.placeScroll = m_pickerPlaceScroll;
    s.pressed = m_sheetHand >= 0 ? m_pickerPressed : PickerHit{};
    for (int pass = 0; pass < 2 && s.hover.control == PickerControl::None; ++pass) {
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.active == (pass == 0) && r.onPanel && r.panelId == kSheetId) {
                s.hover = m_pickerPanel.hitTest(r.panelU, r.panelV, s, m_browser.listing(), m_browser.places());
            }
        }
    }
    return s;
}

void Overlay::setSettingsTab(SettingsTab tab) {
    if (tab != m_settingsTab) setQualityView(QualityView::Main);
    if (tab != SettingsTab::Shortcuts) stopShortcutCapture();
    if (tab == SettingsTab::Updates && tab != m_settingsTab) m_notesScroll = 0;  // notes open at the top
    m_settingsTab = tab;
    switch (tab) {
        case SettingsTab::Headset:
            m_quality.refresh();
            refreshHeadsetVolume();
            break;
        case SettingsTab::Quality: m_quality.refresh(); break;
        case SettingsTab::Audio: m_audio.refresh(); break;
        case SettingsTab::Recording: refreshCaptureSettings(); break;
        case SettingsTab::Overlay: refreshRepairInfo(); break;
        default: break;
    }
}

// ---- Recording (Pimax Play's capture settings) and the repair task ----------------------------------------

namespace {
struct Option {
    const wchar_t* value;
    const wchar_t* label;
};
constexpr Option kResolutions[] = {{L"auto", L"Auto"}, {L"1080p", L"1080p"}, {L"1440p", L"1440p"}, {L"2160p", L"4K"}};
constexpr Option kAspects[] = {{L"original", L"Original"}, {L"16:9", L"16:9"}, {L"21:9", L"21:9"}, {L"9:16", L"9:16"}};
constexpr Option kEyes[] = {{L"left", L"Left eye"}, {L"right", L"Right eye"}, {L"both", L"Both eyes"}};
constexpr Option kFrameRates[] = {{L"30", L"30 FPS"}, {L"60", L"60 FPS"}};
constexpr Option kShotFormats[] = {{L"png", L"PNG"}, {L"jpg", L"JPEG"}};
constexpr int kMinBitrate = 5, kMaxBitrate = 50;

template <size_t N>
SettingsPanel::Choice choiceOf(const Option (&options)[N], const std::wstring& value) {
    SettingsPanel::Choice c;
    for (size_t i = 0; i < N; ++i) {
        c.labels.push_back(options[i].label);
        if (value == options[i].value) c.selected = static_cast<int>(i);
    }
    return c;
}

template <size_t N>
const wchar_t* optionAt(const Option (&options)[N], int index) {
    return index >= 0 && index < static_cast<int>(N) ? options[index].value : nullptr;
}

// "C:\Users\me\Videos\PimaxEVO\Recordings" -> "Videos\PimaxEVO\Recordings".
std::wstring shortFolder(const std::wstring& path) {
    PWSTR videos = nullptr;
    std::wstring prefix;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_DEFAULT, nullptr, &videos))) prefix = videos;
    CoTaskMemFree(videos);
    if (!prefix.empty() && path.size() > prefix.size() && _wcsnicmp(path.c_str(), prefix.c_str(), prefix.size()) == 0) {
        return L"Videos" + path.substr(prefix.size());
    }
    return path;
}

std::string utf8Json(const wchar_t* value) { return jsonString(value); }
}  // namespace

void Overlay::refreshCaptureSettings() {
    CaptureSettings fresh;
    const bool found = loadCaptureSettings(fresh);
    // Without Play's file, changes made here last until the overlay restarts.
    if (found || !m_captureLoaded) m_capture = fresh;
    m_captureLoaded = true;
    m_captureFound = found;
}

CaptureSettings Overlay::captureSettings() {
    refreshCaptureSettings();
    return m_capture;
}

void Overlay::changeCapture(const char* key, const std::string& rawValue) {
    m_captureSaveFailed = m_captureFound && !saveCaptureSetting(key, rawValue);
}

void Overlay::activateRecordingSetting(const SettingsHit& hit) {
    auto pick = [&](auto& options, std::wstring& field, const char* key) {
        if (const wchar_t* v = optionAt(options, hit.index); v && field != v) {
            field = v;
            changeCapture(key, utf8Json(v));
        }
    };
    switch (hit.control) {
        case SettingsControl::RecResolution: pick(kResolutions, m_capture.resolution, "videoRes"); break;
        case SettingsControl::RecAspect: pick(kAspects, m_capture.aspect, "videoAspect"); break;
        case SettingsControl::RecEye: pick(kEyes, m_capture.eye, "videoEyeMode"); break;
        case SettingsControl::RecFps:
            if (const wchar_t* v = optionAt(kFrameRates, hit.index)) {
                const int fps = *normalizeFps(v);
                if (fps != m_capture.fps) {
                    m_capture.fps = fps;
                    changeCapture("videoRecordFps", utf8Json(v));  // Play keeps it as a string
                }
            }
            break;
        case SettingsControl::RecMic:
            m_capture.mic = !m_capture.mic;
            changeCapture("videoIncludeMicAudio", m_capture.mic ? "true" : "false");
            break;
        case SettingsControl::RecWatermark:
            m_capture.watermark = !m_capture.watermark;
            changeCapture("videoRecordWatermark", m_capture.watermark ? "true" : "false");
            break;
        case SettingsControl::ShotEye: pick(kEyes, m_capture.screenshotEye, "screenshotViewport"); break;
        case SettingsControl::ShotFormat: pick(kShotFormats, m_capture.screenshotFormat, "screenshotFormat"); break;
        default: break;
    }
}

void Overlay::setRecordBitrate(float sliderValue) {
    m_capture.bitrateMbps = kMinBitrate + static_cast<int>(std::lround(sliderValue * (kMaxBitrate - kMinBitrate)));
}

void Overlay::fillRecordingState(SettingsPanel::State& s) const {
    s.recResolution = choiceOf(kResolutions, m_capture.resolution);
    s.recAspect = choiceOf(kAspects, m_capture.aspect);
    s.recEye = choiceOf(kEyes, m_capture.eye);
    s.recFps = choiceOf(kFrameRates, m_capture.fps == 30 ? L"30" : L"60");
    s.recBitrate = static_cast<float>(m_capture.bitrateMbps - kMinBitrate) / (kMaxBitrate - kMinBitrate);
    s.recBitrateText = std::to_wstring(m_capture.bitrateMbps) + L" Mbps";
    s.recMic = m_capture.mic;
    s.recWatermark = m_capture.watermark;
    s.shotEye = choiceOf(kEyes, m_capture.screenshotEye);
    s.shotFormat = choiceOf(kShotFormats, m_capture.screenshotFormat);
    if (!m_captureFound) {
        s.recordingNote = L"Pimax Play's settings not found: changes last until restart";
        s.recordingNoteWarn = true;
    } else if (m_captureSaveFailed) {
        s.recordingNote = L"Couldn't save to Pimax Play's settings";
        s.recordingNoteWarn = true;
    } else {
        s.recordingNote = L"Shared with Pimax Play (read when it starts) \u00B7 " + shortFolder(m_capture.recordDir);
    }
}

// What the repair task can do, from what install.ps1 left in %ProgramData%\PVRBetterOverlay (readable by users).
void Overlay::refreshRepairInfo() {
    m_repair = {};
    wchar_t programData[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"ProgramData", programData, MAX_PATH)) return;
    const std::wstring dir = std::wstring(programData) + L"\\PVRBetterOverlay";
    std::string text;
    if (FILE* f = _wfsopen((dir + L"\\install.json").c_str(), L"rb", _SH_DENYNO)) {
        char buf[4096];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
        fclose(f);
    }
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    winrt::Windows::Data::Json::JsonObject record{nullptr};
    if (text.empty() || !winrt::Windows::Data::Json::JsonObject::TryParse(winrt::to_hstring(text), record)) return;
    m_repair.installed = true;
    // Installs before this setting existed always registered the task.
    m_repair.task = !record.HasKey(L"RepairTask") ||
                    record.GetNamedValue(L"RepairTask").ValueType() != winrt::Windows::Data::Json::JsonValueType::Boolean ||
                    record.GetNamedBoolean(L"RepairTask");
    std::string script;
    if (FILE* f = _wfsopen((dir + L"\\repair.ps1").c_str(), L"rb", _SH_DENYNO)) {
        char buf[4096];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) script.append(buf, n);
        fclose(f);
    }
    m_repair.followsSwitch = script.find("auto_repair") != std::string::npos;
}

void Overlay::fillRepairState(SettingsPanel::State& s) const {
    s.autoRepair = m_settings.autoRepair;
    s.autoRepairEnabled = m_repair.installed && m_repair.task;
    if (!m_repair.installed) {
        s.autoRepairNote = L"Not installed with install.cmd, so there's no repair task.";
    } else if (!m_repair.task) {
        s.autoRepairNote = L"The repair task was left out at install. Run install.cmd again to add it.";
    } else if (!m_repair.followsSwitch && !m_settings.autoRepair) {
        // A missing auto_repair reads as on (and is written at start), which is what a task from before the switch
        // does anyway; only turning it off needs the newer task, and its script is admin-only.
        s.autoRepairNote = L"The installed repair task is from before this switch and still repairs: run install.cmd from this version once.";
    }
}

void Overlay::setQualityView(QualityView view) {
    if (view == m_qualityView) return;
    if (m_qualityView == QualityView::NewProfile) {
        m_keys.setCapture(nullptr);
        if (m_keyboardForName) setKeyboardOpen(false);
        m_keyboardForName = false;
    }
    m_qualityView = view;
    m_confirmProfileId.clear();
    m_deleteProfileId.clear();
    m_quality.clearMessage();
    if (view == QualityView::Profiles) {
        m_profileScroll = 0;
        m_quality.refresh();
    } else if (view == QualityView::NewProfile) {
        m_nameForPreset = false;
        m_newName.clear();
        m_newNameNote = L"Type the name on the virtual keyboard. Enter creates the profile, Esc cancels.";
        m_newNameError = false;
        m_captureCaps = false;
        if (m_gameList.empty()) m_games.refresh();  // name suggestions
        m_keyboardForName = !m_keyboardOpen;
        setKeyboardOpen(true);
        m_keys.setCapture([this](uint16_t vk) { onNameKey(vk); });
    }
    LOG("quality view: %s", view == QualityView::Main ? "main" : view == QualityView::Profiles ? "profiles" : "new profile");
}

void Overlay::onNameKey(uint16_t vk) {
    switch (vk) {
        case VK_BACK:
            if (!m_newName.empty()) {
                m_newName.pop_back();
                if (!m_newName.empty() && IS_HIGH_SURROGATE(m_newName.back())) m_newName.pop_back();
            }
            m_newNameError = false;
            return;
        case VK_RETURN:
            if (m_nameForPreset) createPresetFromName();
            else createProfileFromName();
            return;
        case VK_ESCAPE:
            if (m_nameForPreset) setWidgetsView(WidgetsView::Plugin);
            else setQualityView(QualityView::Main);
            return;
        case VK_CAPITAL: m_captureCaps = !m_captureCaps; return;
        case VK_TAB:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN: return;
        default: break;
    }
    const bool ctrl = m_keys.vkDown(VK_LCONTROL) || m_keys.vkDown(VK_RCONTROL);
    const bool alt = m_keys.vkDown(VK_LMENU) || m_keys.vkDown(VK_RMENU);
    const bool altGr = m_keys.vkDown(VK_RMENU) || (ctrl && alt);
    if ((ctrl || alt) && !altGr) return;  // shortcuts don't type
    BYTE state[256] = {};
    if (m_keys.shiftDown()) state[VK_SHIFT] = 0x80;
    if (m_captureCaps) state[VK_CAPITAL] = 0x01;
    if (altGr) state[VK_CONTROL] = state[VK_MENU] = 0x80;
    HKL hkl = m_keyboardLayout ? reinterpret_cast<HKL>(m_keyboardLayout) : GetKeyboardLayout(0);
    wchar_t buf[8] = {};
    // Flag 4: leave the thread's dead-key state alone (Windows 10 1607+).
    const int n = ToUnicodeEx(vk, MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl), state, buf, 8, 4, hkl);
    for (int i = 0; i < n; ++i) {
        if (buf[i] >= 0x20 && buf[i] != 0x7F && m_newName.size() < 60) m_newName.push_back(buf[i]);
    }
    if (n > 0) m_newNameError = false;
}

void Overlay::createProfileFromName() {
    const QualityState q = m_quality.state();
    std::vector<std::wstring> titles;
    for (const auto& p : q.profiles) titles.push_back(p.title);
    const auto error = pimax::validateProfileName(m_newName, titles);
    if (error != pimax::NameError::None) {
        m_newNameNote = pimax::nameErrorText(error);
        m_newNameError = true;
        return;
    }
    m_quality.createProfile(m_newName);
    setQualityView(QualityView::Main);
}

void Overlay::chooseProfile(int index) {
    const QualityState q = m_quality.state();
    if (index < 0 || index >= static_cast<int>(q.profiles.size())) return;
    const std::string& id = q.profiles[index].id;
    if (id == q.currentId) {
        setQualityView(QualityView::Main);
        return;
    }
    m_deleteProfileId.clear();
    if (q.modified && m_confirmProfileId != id) {
        m_confirmProfileId = id;  // ask first: switching drops the unsaved changes
        return;
    }
    LOG("profile: switching to %s", id.c_str());
    m_quality.switchProfile(id);
    setQualityView(QualityView::Main);
}

void Overlay::openGameSettings(size_t index) {
    if (index >= m_gameList.size()) return;
    const Game& game = m_gameList[index];
    LOG("game settings: %ls (%ls)", game.name.c_str(), game.id.c_str());
    m_gameSettingsId = game.id;
    m_gameSettingsName = game.name;
    m_quality.loadGame(game.id);
    setSettingsTab(SettingsTab::Game);
    openSheet(Sheet::Settings);
}

// ---- Widgets ---------------------------------------------------------------------------------------------

bool Overlay::arranging() const { return m_widgetsOk && m_visible && m_sheet == Sheet::Widgets; }

// A game's name as its exe describes itself (FileDescription, e.g. "Le Mans Ultimate"), else the file name.
static std::wstring gameDisplayName(const std::wstring& path) {
    std::wstring name = path.substr(path.find_last_of(L"\\/") + 1);
    if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) name.resize(name.size() - 4);
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (size == 0) return name;
    std::vector<uint8_t> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return name;
    struct Translation {
        WORD language, codePage;
    }* translations = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translations), &bytes) ||
        bytes < sizeof(Translation)) {
        return name;
    }
    wchar_t key[64];
    swprintf(key, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", translations[0].language, translations[0].codePage);
    wchar_t* text = nullptr;
    UINT chars = 0;
    if (VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&text), &chars) && text && chars > 1) {
        std::wstring described(text);
        while (!described.empty() && iswspace(described.back())) described.pop_back();
        // Engines often leave a generic description; a name that says nothing is no better than the file's.
        if (!described.empty() && described.size() <= 40 && _wcsicmp(described.c_str(), L"game") != 0) return described;
    }
    return name;
}

// Whether an OpenVR game runs on OpenComposite: its folder has OpenComposite's openvr_api.dll in place of Valve's.
static bool usesOpenComposite(const std::wstring& gamePath) {
    const std::wstring dll = gamePath.substr(0, gamePath.find_last_of(L"\\/") + 1) + L"openvr_api.dll";
    FILE* f = _wfsopen(dll.c_str(), L"rb", _SH_DENYNO);
    if (!f) return false;
    std::string data(16 * 1024 * 1024, '\0');
    data.resize(fread(data.data(), 1, data.size(), f));
    fclose(f);
    return data.find("OpenComposite") != std::string::npos;
}

void Overlay::updateGameExe() {
    if (m_otherAppPid == m_gameExePid) return;
    m_gameExePid = m_otherAppPid;
    m_gameExe.clear();
    m_gameName.clear();
    m_gameRecenterMath = GameRecenterMath::Standard;
    if (!m_otherAppPid) return;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, m_otherAppPid);
    if (!process) return;
    wchar_t path[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    if (QueryFullProcessImageNameW(process, 0, path, &size)) {
        std::wstring exe(path, size);
        exe = exe.substr(exe.find_last_of(L"\\/") + 1);
        for (auto& c : exe) c = static_cast<wchar_t>(towlower(c));
        m_gameExe = exe;
        m_gameName = gameDisplayName(std::wstring(path, size));
        const bool openComposite = usesOpenComposite(std::wstring(path, size));
        if (openComposite) m_gameRecenterMath = GameRecenterMath::OpenComposite;
        LOG("game in front: %ls (pid %u, \"%ls\"%s)", m_gameExe.c_str(), m_otherAppPid, m_gameName.c_str(),
            openComposite ? ", OpenComposite" : "");
    }
    CloseHandle(process);
}

void Overlay::pushLayerGroup(LayerGroup& g, const char* name, std::vector<const pvrLayerHeader*>& layerPtrs, size_t reserved,
                             const pvrPosef& head, double now) {
    g.quads.clear();
    if (g.layers.empty()) return;
    const size_t used = layerPtrs.size() + reserved;
    const size_t room = used < pvrMaxLayerCount ? pvrMaxLayerCount - used : 0;
    size_t asQuads = g.layers.size();
    // While recording or taking a screenshot all of them go into one eye-buffer layer: Pimax's capture
    // misplaces quad layers (the capture rule in overlay.h). Otherwise only those past the runtime's layer
    // limit share it.
    if (asQuads > room || m_recordMode) {
        if (!g.tried) {
            g.tried = true;
            g.ok = g.eye.initialize(m_env, m_session, m_device.get(), m_context.get(), kContentLayerDensity, name);
            LOG("%s: eye-buffer layer %s", name, g.ok ? "ready" : "unavailable");
        }
        if (m_recordMode && g.ok && room > 0) {
            asQuads = 0;
        } else if (asQuads > room) {
            asQuads = g.ok && room > 0 ? room - 1 : room;
        }
    }
    g.quads.reserve(pvrMaxLayerCount);  // layerPtrs points into it
    for (size_t i = 0; i < asQuads; ++i) {
        const auto& w = g.layers[i];
        pvrLayerQuad q{};
        q.Header.Type = pvrLayerType_Quad;
        q.Header.Flags = w.headLocked ? pvrLayerFlag_HeadLocked : 0;
        q.ColorTexture = w.chain;
        q.Viewport = {0, 0, w.width, w.height};
        q.QuadPoseCenter = toPvr(w.pose);
        q.QuadSize = {w.widthM, w.heightM};
        g.quads.push_back(q);
    }
    for (const auto& q : g.quads) layerPtrs.push_back(&q.Header);
    if (asQuads < g.layers.size() && g.ok && room > 0) {
        std::vector<TexturedQuad> rest;
        for (size_t i = asQuads; i < g.layers.size(); ++i) {
            const auto& w = g.layers[i];
            rest.push_back({w.worldPose, w.widthM, w.heightM, w.srv});
        }
        if (g.eye.renderTexturedQuads(head, now, rest, g.eyeLayer)) layerPtrs.push_back(&g.eyeLayer.Header);
    }
}

void Overlay::pushWidgetLayers(std::vector<const pvrLayerHeader*>& layerPtrs, size_t reserved, const pvrPosef& head,
                               double now) {
    m_widgetGroup.layers.clear();
    if (m_widgetsOk && (!m_widgetsHidden || arranging())) m_widgets.layers(m_widgetGroup.layers);
    pushLayerGroup(m_widgetGroup, "widgets", layerPtrs, reserved, head, now);
}

void Overlay::setWidgetsView(WidgetsView view) {
    if (view == m_widgetsView) return;
    stopShortcutCapture();
    if (m_widgetsView == WidgetsView::NewPreset) {
        m_keys.setCapture(nullptr);
        if (m_keyboardForName) setKeyboardOpen(false);
        m_keyboardForName = false;
    }
    m_widgetsView = view;
    m_widgetsScroll = 0;
    m_deletePreset = -1;
    m_removeConfirm = false;
    if (view == WidgetsView::NewPreset) {
        m_nameForPreset = true;
        m_newName.clear();
        m_newNameNote = L"Type the name on the virtual keyboard. Enter creates the preset, Esc cancels.";
        m_newNameError = false;
        m_captureCaps = false;
        m_keyboardForName = !m_keyboardOpen;
        setKeyboardOpen(true);
        m_keys.setCapture([this](uint16_t vk) { onNameKey(vk); });
    } else if (view == WidgetsView::Import) {
        m_importPaths = widgets::PluginHost::importCandidates();
        m_widgetsMessage.clear();
    }
}

void Overlay::openPluginPage(const std::string& id, WidgetsTab tab) {
    m_pluginPage = id;
    m_widgetsTab = tab;
    m_widgetsMessage.clear();
    if (m_widgetsView == WidgetsView::Plugin) m_widgetsScroll = 0;
    setWidgetsView(WidgetsView::Plugin);
    LOG("sheet: plugin %s", id.c_str());
}

void Overlay::createPresetFromName() {
    const std::wstring error = m_widgets.createPreset(m_pluginPage, m_newName);
    if (!error.empty()) {
        m_newNameNote = error;
        m_newNameError = true;
        return;
    }
    setWidgetsView(WidgetsView::Plugin);
}

void Overlay::activateWidgets(const WidgetsHit& hit) {
    const auto plugins = m_widgets.pluginRows();
    const auto rows = m_widgets.entriesOf(m_pluginPage);
    const auto pickRow = [&](int i) -> int { return i >= 0 && i < static_cast<int>(rows.size()) ? static_cast<int>(rows[i]) : -1; };
    const auto& preset = m_widgets.preset(m_pluginPage);
    const auto names = m_widgets.presetNames(m_pluginPage);
    const bool pageValid = m_widgetPage < m_widgets.count();
    switch (hit.control) {
        case WidgetsControl::Close: openSheet(Sheet::None); break;
        case WidgetsControl::Back:
            setWidgetsView(m_widgetsView == WidgetsView::Widget || m_widgetsView == WidgetsView::NewPreset ? WidgetsView::Plugin
                                                                                                         : WidgetsView::Plugins);
            break;
        case WidgetsControl::PluginOpen:
            if (hit.index >= 0 && hit.index < static_cast<int>(plugins.size())) openPluginPage(plugins[hit.index].id, WidgetsTab::Widgets);
            break;
        case WidgetsControl::PluginToggle:
            if (hit.index >= 0 && hit.index < static_cast<int>(plugins.size())) {
                m_widgets.setPluginEnabled(plugins[hit.index].id, !plugins[hit.index].enabled);
                updateInputWanted();
            }
            break;
        case WidgetsControl::PluginSwitch:
            m_widgets.setPluginEnabled(m_pluginPage, !m_widgets.pluginEnabled(m_pluginPage));
            updateInputWanted();
            break;
        case WidgetsControl::Tab:
            stopShortcutCapture();
            m_widgetsTab = static_cast<WidgetsTab>(std::clamp(hit.index, 0, static_cast<int>(WidgetsTab::About)));
            m_widgetsScroll = 0;
            m_deletePreset = -1;
            m_removeConfirm = false;
            m_widgetsMessage.clear();
            break;
        case WidgetsControl::WidgetToggle:
            if (const int e = pickRow(hit.index); e >= 0) m_widgets.setEnabled(e, !m_widgets.placement(e).enabled);
            break;
        case WidgetsControl::WidgetOpen:
            if (const int e = pickRow(hit.index); e >= 0) {
                m_widgetPage = static_cast<size_t>(e);
                setWidgetsView(WidgetsView::Widget);
            }
            break;
        case WidgetsControl::Anchor:
            if (pageValid) m_widgets.setAnchor(m_widgetPage, static_cast<widgets::Anchor>(hit.index));
            break;
        case WidgetsControl::Opacity:
            if (pageValid) m_widgets.setOpacity(m_widgetPage, hit.index);
            break;
        case WidgetsControl::Locked:
            if (pageValid) m_widgets.setLocked(m_widgetPage, !m_widgets.placement(m_widgetPage).locked);
            break;
        case WidgetsControl::Option:
            if (pageValid) m_widgets.setOption(m_widgetPage, static_cast<size_t>(hit.index / 16), hit.index % 16);
            break;
        case WidgetsControl::WidgetStyle:
            if (pageValid) {
                std::optional<widgets::Style> own;
                if (hit.index > 0) own = static_cast<widgets::Style>(std::min(hit.index, widgets::kStyleCount) - 1);
                m_widgets.setWidgetStyle(m_widgetPage, own);
            }
            break;
        case WidgetsControl::ResetPlace:
            if (pageValid) m_widgets.resetPlacement(m_widgetPage);
            break;
        case WidgetsControl::Style:
            m_widgets.setStyle(m_pluginPage, static_cast<widgets::Style>(std::clamp(hit.index, 0, widgets::kStyleCount - 1)));
            break;
        case WidgetsControl::Background: m_widgets.setTransparent(m_pluginPage, hit.index == 1); break;
        case WidgetsControl::AllAnchor: m_widgets.setAllAnchors(m_pluginPage, static_cast<widgets::Anchor>(hit.index)); break;
        case WidgetsControl::GazeDim: m_widgets.setGazeDim(m_pluginPage, !preset.gazeDim); break;
        case WidgetsControl::GameLink:
            if (!m_gameExe.empty()) {
                m_widgets.linkGame(m_pluginPage, m_gameExe, preset.game != m_gameExe);
            } else if (!preset.game.empty()) {
                m_widgets.linkGame(m_pluginPage, preset.game, false);
            }
            break;
        case WidgetsControl::PresetItem:
            if (hit.index >= 0 && hit.index < static_cast<int>(names.size())) m_widgets.activatePreset(m_pluginPage, names[hit.index]);
            m_deletePreset = -1;
            break;
        case WidgetsControl::PresetDelete: m_deletePreset = hit.index; break;
        case WidgetsControl::PresetNew: setWidgetsView(WidgetsView::NewPreset); break;
        case WidgetsControl::Setting:
            m_widgets.setSetting(m_pluginPage, static_cast<size_t>(hit.index / 16), hit.index % 16);
            break;
        case WidgetsControl::ShortcutField: shortcutFieldClicked(m_pluginPage, hit.index / 2, hit.index % 2, m_frameNow); break;
        case WidgetsControl::ShortcutClear: clearShortcut(m_pluginPage, hit.index / 2, hit.index % 2); break;
        case WidgetsControl::Remove: m_removeConfirm = true; break;
        case WidgetsControl::Confirm:
            if (m_widgetsTab == WidgetsTab::Presets && m_deletePreset >= 0 && m_deletePreset < static_cast<int>(names.size())) {
                m_widgets.deletePreset(m_pluginPage, names[m_deletePreset]);
            } else if (m_widgetsTab == WidgetsTab::About && m_removeConfirm && !widgets::isBuiltinPlugin(m_pluginPage)) {
                bool ok = false;
                const std::wstring message = m_widgets.removePlugin(m_pluginPage, ok);
                if (ok) {
                    std::erase_if(m_settings.pluginShortcuts, [&](const auto& s) { return s.first.rfind(m_pluginPage + "/", 0) == 0; });
                    m_settings.save(m_settingsPath);
                    updateInputWanted();
                    setWidgetsView(WidgetsView::Plugins);
                    m_pluginPage.clear();
                }
                m_widgetsMessage = message;
                m_widgetsMessageError = !ok;
            }
            m_deletePreset = -1;
            m_removeConfirm = false;
            break;
        case WidgetsControl::Cancel:
            m_deletePreset = -1;
            m_removeConfirm = false;
            break;
        case WidgetsControl::NameCreate: createPresetFromName(); break;
        case WidgetsControl::NameCancel: setWidgetsView(WidgetsView::Plugin); break;
        case WidgetsControl::Import: setWidgetsView(WidgetsView::Import); break;
        case WidgetsControl::Rescan: {
            m_widgets.rescanPlugins();
            m_importPaths = widgets::PluginHost::importCandidates();
            const size_t n = m_widgets.pluginRows().size() - 2;
            m_widgetsMessage = n == 0 ? L"No plugins installed." : n == 1 ? L"1 plugin installed." : std::to_wstring(n) + L" plugins installed.";
            m_widgetsMessageError = false;
            break;
        }
        case WidgetsControl::ImportItem:
            if (hit.index >= 0 && hit.index < static_cast<int>(m_importPaths.size())) {
                bool ok = false;
                const std::wstring message = m_widgets.installPlugin(m_importPaths[hit.index], ok);
                if (ok) setWidgetsView(WidgetsView::Plugins);
                m_widgetsMessage = message;
                m_widgetsMessageError = !ok;
            }
            break;
        case WidgetsControl::None: break;
    }
}

WidgetsPanel::State Overlay::widgetsState() const {
    WidgetsPanel::State s;
    s.tab = m_widgetsTab;
    s.view = m_widgetsView;
    s.scroll = m_widgetsScroll;
    s.message = m_widgetsMessage;
    s.messageError = m_widgetsMessageError;
    if (!m_widgetsOk) return s;

    const auto rows = m_widgets.pluginRows();
    const widgets::PluginRow* page = nullptr;
    for (const auto& r : rows) {
        WidgetsPanel::PluginCard c;
        c.name = r.name;
        c.description = r.description;
        c.detail = r.builtin ? r.author : (r.version.empty() ? L"" : L"v" + r.version + L" · ") + (r.author.empty() ? L"Installed" : r.author);
        c.detail += L" · " + std::to_wstring(r.widgetsOn) + L" of " + std::to_wstring(r.widgets) + L" widgets on";
        c.status = r.builtin ? L"" : r.status;
        c.on = r.enabled;
        c.failed = r.failed;
        c.running = r.running;
        s.plugins.push_back(c);
        if (r.id == m_pluginPage) page = &r;
    }
    if (page) {
        const std::string& id = page->id;
        s.pluginName = page->name;
        s.pluginOn = page->enabled;
        s.tabs = {WidgetsTab::Widgets, WidgetsTab::Look, WidgetsTab::Presets};
        if (page->hasSettings) s.tabs.push_back(WidgetsTab::Settings);
        if (!m_widgets.shortcutsOf(id).empty()) s.tabs.push_back(WidgetsTab::Shortcuts);
        s.tabs.push_back(WidgetsTab::About);
        if (std::find(s.tabs.begin(), s.tabs.end(), s.tab) == s.tabs.end()) s.tab = WidgetsTab::Widgets;

        bool firstAnchor = true;
        for (const size_t i : m_widgets.entriesOf(id)) {
            const auto& p = m_widgets.placement(i);
            WidgetsPanel::WidgetCard card;
            card.name = m_widgets.info(i).name;
            card.on = p.enabled;
            card.detail = widgets::anchorName(p.anchor);
            if (p.style && page->builtin) card.detail += std::wstring(L" · ") + widgets::styleName(*p.style);
            if (p.locked) card.detail += L" · locked";
            if (s.tab == WidgetsTab::Widgets && s.view == WidgetsView::Plugin) card.thumb = m_widgets.widgetThumbnail(i);
            s.widgets.push_back(card);
            if (p.anchor != widgets::Anchor::Head) {
                const int anchor = static_cast<int>(p.anchor);
                s.allAnchor = firstAnchor || s.allAnchor == anchor ? anchor : -1;
                firstAnchor = false;
            }
        }

        const auto& preset = m_widgets.preset(id);
        s.style = static_cast<int>(preset.style);
        s.transparent = preset.transparent;
        s.gazeDim = preset.gazeDim;
        s.drawsItself = !page->builtin;
        for (int k = 0; k < widgets::kStyleCount; ++k) {
            const auto style = static_cast<widgets::Style>(k);
            WidgetsPanel::ThemeCard t;
            t.name = widgets::styleName(style);
            t.description = widgets::styleDescription(style);
            if (page->builtin && s.tab == WidgetsTab::Look) t.thumb = m_widgets.themeThumbnail(id, style, preset.transparent);
            s.themes.push_back(t);
        }

        s.gameName = m_gameExe;
        s.linkedGame = preset.game;
        s.gameLinked = m_gameExe.empty() ? !preset.game.empty() : preset.game == m_gameExe;
        s.presets = m_widgets.presetNames(id);
        for (size_t i = 0; i < s.presets.size(); ++i) {
            if (s.presets[i] == preset.name) s.activePreset = static_cast<int>(i);
        }
        s.deletePreset = m_deletePreset;

        const auto& defs = m_widgets.settingsOf(id);
        for (size_t k = 0; k < defs.size(); ++k) s.settings.push_back({defs[k].label, defs[k].choices, m_widgets.setting(id, k)});

        if (s.tab == WidgetsTab::Shortcuts) {
            std::wstring missing;
            for (const auto& def : m_widgets.shortcutsOf(id)) {
                const auto it = m_settings.pluginShortcuts.find(id + "/" + def.id);
                s.shortcuts.push_back(shortcutRow(def.name, it != m_settings.pluginShortcuts.end() ? it->second : std::array<InputCode, 2>{}, missing));
                s.shortcuts.back().description = def.description;
            }
            if (m_capturePlugin == id) {
                s.captureRow = m_captureRow;
                s.captureColumn = m_captureColumn;
            }
            s.shortcutNote = !page->enabled && m_captureRow < 0 ? L"This plugin is off: its shortcuts do nothing until you switch it on."
                                                               : shortcutNoteText(missing, s.shortcutNoteWarn);
            if (s.shortcutNote.empty()) s.shortcutNote = L"Shortcuts work over games too. The game still gets the key or button.";
        }

        s.aboutText = page->description.empty() ? L"No description." : page->description;
        if (page->builtin) {
            s.about.push_back({L"Comes with", L"PVRBetterOverlay"});
        } else {
            if (!page->version.empty()) s.about.push_back({L"Version", page->version});
            if (!page->author.empty()) s.about.push_back({L"Author", page->author});
            s.about.push_back({L"Status", page->status});
            s.about.push_back({L"Folder", page->folder});
        }
        s.about.push_back({L"Widgets", std::to_wstring(page->widgets) + L" (" + std::to_wstring(page->widgetsOn) + L" on)"});
        s.removable = !page->builtin;
        s.removeConfirm = m_removeConfirm;
    }
    if (m_widgetsView == WidgetsView::Widget && m_widgetPage < m_widgets.count()) {
        const auto& info = m_widgets.info(m_widgetPage);
        const auto& p = m_widgets.placement(m_widgetPage);
        s.widgetName = info.name;
        s.widgetDescription = info.description;
        s.anchor = static_cast<int>(p.anchor);
        s.opacity = p.opacity;
        s.locked = p.locked;
        if (page && page->builtin) {
            const widgets::Style global = m_widgets.preset(page->id).style;
            s.widgetThemes.push_back({L"As global", std::wstring(L"Now ") + widgets::styleName(global),
                                      m_widgets.widgetThemeThumbnail(m_widgetPage, global)});
            for (int k = 0; k < widgets::kStyleCount; ++k) {
                const auto style = static_cast<widgets::Style>(k);
                s.widgetThemes.push_back({widgets::styleName(style), widgets::styleDescription(style),
                                          m_widgets.widgetThemeThumbnail(m_widgetPage, style)});
            }
            s.widgetStyle = p.style ? static_cast<int>(*p.style) + 1 : 0;
        }
        for (const auto& o : info.options) {
            WidgetsPanel::Option opt;
            opt.label = o.label;
            opt.choices = o.choices;
            opt.selected = o.defaultIndex;
            if (const auto it = p.options.find(o.key); it != p.options.end() && it->second >= 0 &&
                                                        it->second < static_cast<int>(o.choices.size())) {
                opt.selected = it->second;
            }
            s.options.push_back(opt);
        }
    }
    s.newName = m_newName;
    s.caret = GetTickCount64() % 1000 < 600;
    s.newNameNote = m_newNameNote;
    s.newNameError = m_newNameError;
    for (const auto& path : m_importPaths) s.imports.push_back(path.substr(path.find_last_of(L"\\/") + 1));

    // Hover last: hit testing needs the lists. The hand driving the cursor wins.
    for (int pass = 0; pass < 2 && s.hover.control == WidgetsControl::None; ++pass) {
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.active == (pass == 0) && r.onPanel && r.panelId == kSheetId) s.hover = m_widgetsPanel.hitTest(r.panelU, r.panelV, s);
        }
    }
    s.pressed = m_sheetHand >= 0 ? m_widgetsPressed : WidgetsHit{};
    return s;
}

// ---- Windows shown in VR ---------------------------------------------------------------------------------

void Overlay::updateWindows(double now, float dt, const Pose& head, bool headValid, const std::vector<QuadPlacement>& placements,
                            const std::vector<size_t>& shown, bool arrangingNow) {
    if (!m_windowsOk) return;
    WindowHost::Frame f;
    f.now = now;
    f.dt = dt;
    f.head = head;
    f.headValid = headValid;
    f.anchor = m_anchor;
    f.anchorValid = m_anchorValid;
    f.overlayVisible = m_visible && m_anchorValid;
    f.arranging = arrangingNow;
    f.recording = m_recordMode;
    // Where the screens are (seen from the recentered pose), so new windows go beside them, at their scale.
    float lo = 1e9f, hi = -1e9f;
    for (size_t k = 0; k < placements.size() && k < shown.size(); ++k) {
        const QuadPlacement& q = placements[k];
        for (const float side : {-0.5f, 0.5f}) {
            const Vec3 edge = q.pose.position + rotate(q.pose.orientation, {side * q.widthM, 0, 0});
            const float a = std::atan2(edge.x, -edge.z);
            lo = std::min(lo, a);
            hi = std::max(hi, a);
        }
        const MonitorRect& rect = m_screens[shown[k]].info.rect;
        if (rect.primary || k == 0) {
            f.metersPerPixel = q.widthM / static_cast<float>(std::max(1L, rect.width()));
            f.screensY = q.pose.position.y;
            f.screensDistance = std::hypot(q.pose.position.x, q.pose.position.z);
        }
    }
    if (lo <= hi) {
        // "Screens to you" may have turned the screens away from the recentered pose: beside where they are now.
        const float turn = yawOf(m_anchor.orientation) - yawOf(m_screensAnchor.orientation);
        f.screens = {lo + turn, hi + turn};
    }
    m_windows.update(f);

    // Keep the list of open windows current while it's on screen.
    if (m_sheet == Sheet::Windows && m_windowsTab == WindowsTab::Open && m_windowsView == WindowsView::List &&
        now >= m_nextOpenWindowsRefresh) {
        if (m_nextOpenWindowsRefresh != 0) m_windows.refreshOpenWindows();
        m_nextOpenWindowsRefresh = now + 2.0;
    }
    if (m_windowsView == WindowsView::Window && m_windowPage >= m_windows.count()) setWindowsView(WindowsView::List);
}

void Overlay::setWindowsView(WindowsView view) {
    if (view == m_windowsView) return;
    m_windowsView = view;
    m_windowsScroll = 0;
}

void Overlay::openWindowPage(size_t window) {
    if (window >= m_windows.count()) return;
    openSheet(Sheet::Windows);
    m_windowsTab = WindowsTab::Added;
    m_windowPage = window;
    setWindowsView(WindowsView::Window);
}

void Overlay::activateWindows(const WindowsHit& hit) {
    const size_t count = m_windows.count();
    const bool pageValid = m_windowPage < count;
    const auto row = [&](int i) { return i >= 0 && static_cast<size_t>(i) < count; };
    switch (hit.control) {
        case WindowsControl::TabAdded:
        case WindowsControl::TabOpen:
            m_windowsTab = hit.control == WindowsControl::TabAdded ? WindowsTab::Added : WindowsTab::Open;
            setWindowsView(WindowsView::List);
            m_windowsScroll = 0;
            m_windowsMessage.clear();
            if (m_windowsTab == WindowsTab::Open) m_windows.refreshOpenWindows();
            break;
        case WindowsControl::Close: openSheet(Sheet::None); break;
        case WindowsControl::Back: setWindowsView(WindowsView::List); break;
        case WindowsControl::RowPin:
            if (row(hit.index)) m_windows.setPinned(hit.index, !m_windows.info(hit.index).pinned);
            break;
        case WindowsControl::RowOpen:
            if (row(hit.index)) openWindowPage(static_cast<size_t>(hit.index));
            break;
        case WindowsControl::OpenItem: {
            const auto& open = m_windows.openWindows();
            if (hit.index < 0 || static_cast<size_t>(hit.index) >= open.size()) break;
            const DesktopWindow& w = open[hit.index];
            const bool ok = m_windows.add(w.hwnd);
            m_windowsMessage = ok ? L"Added “" + w.title + L"” beside your screens." : L"“" + w.title + L"” can't be shown in VR.";
            m_windowsMessageError = !ok;
            break;
        }
        case WindowsControl::Pinned:
            if (pageValid) m_windows.setPinned(m_windowPage, !m_windows.info(m_windowPage).pinned);
            break;
        case WindowsControl::Anchor:
            if (pageValid) m_windows.setAnchor(m_windowPage, hit.index == 1 ? WindowAnchor::Head : WindowAnchor::World);
            break;
        case WindowsControl::Opacity:
            if (pageValid) m_windows.setOpacity(m_windowPage, hit.index);
            break;
        case WindowsControl::ResetPlace:
            if (pageValid) m_windows.resetPlacement(m_windowPage);
            break;
        case WindowsControl::ShowOnDesktop:
            if (pageValid) m_windows.showOnDesktop(m_windowPage);
            break;
        case WindowsControl::Remove:
            if (pageValid) m_windows.remove(m_windowPage);
            setWindowsView(WindowsView::List);
            break;
        case WindowsControl::None: break;
    }
}

WindowsPanel::State Overlay::windowsState() const {
    WindowsPanel::State s;
    s.tab = m_windowsTab;
    s.view = m_windowsView;
    s.scroll = m_windowsScroll;
    s.message = m_windowsMessage;
    s.messageError = m_windowsMessageError;
    if (!m_windowsOk) return s;

    auto status = [](const WindowHost::Info& in) -> std::wstring {
        if (!in.present) return L"Closed: comes back when it opens";
        if (in.failed) return L"Windows won't let it be captured";
        if (!in.onDesktop) return L"Hidden on the desktop";
        if (in.minimized) return L"Minimized";
        return in.anchor == WindowAnchor::Head ? L"With your head" : L"In place";
    };
    for (size_t i = 0; i < m_windows.count(); ++i) {
        const auto in = m_windows.info(i);
        WindowsPanel::Row r;
        r.name = in.title.empty() ? in.exe : in.title;
        r.detail = status(in);
        r.pinned = in.pinned;
        r.present = in.present && in.onDesktop && !in.failed;
        s.rows.push_back(r);
    }
    for (const auto& w : m_windows.openWindows()) {
        s.open.push_back({w.title, w.panel ? L"panel · " + w.exe : w.exe, m_windows.find(w.hwnd) >= 0});
    }
    if (m_windowsView == WindowsView::Window && m_windowPage < m_windows.count()) {
        const auto in = m_windows.info(m_windowPage);
        s.title = in.title.empty() ? in.exe : in.title;
        s.detail = in.exe + L" · " + status(in);
        s.present = in.present;
        s.pinned = in.pinned;
        s.anchor = in.anchor == WindowAnchor::Head ? 1 : 0;
        s.opacity = in.opacity;
    }

    for (int pass = 0; pass < 2 && s.hover.control == WindowsControl::None; ++pass) {
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.active == (pass == 0) && r.onPanel && r.panelId == kSheetId) s.hover = m_windowsPanel.hitTest(r.panelU, r.panelV, s);
        }
    }
    s.pressed = m_sheetHand >= 0 ? m_windowsPressed : WindowsHit{};
    return s;
}

void Overlay::focusForInput(int window) {
    const HWND hwnd = m_windows.hwnd(static_cast<size_t>(std::max(window, 0)));
    if (!hwnd) return;
    const HWND front = GetForegroundWindow();
    if (front == hwnd) return;
    // In a game, remember who has the keyboard (the game's window): it gets it back when the overlay hides.
    if (m_otherAppPid != 0 && !m_focusReturn && front && m_windows.find(front) < 0) {
        m_focusReturn = front;
        LOG("windows: \"%ls\" gets the keyboard back when the overlay hides", windowTitle(front).c_str());
    }
    focusWindow(hwnd);
}

void Overlay::beforePointerInput(const HandRay& ray) {
    if (ray.window >= 0) {
        focusForInput(ray.window);
        const HWND hwnd = m_windows.hwnd(static_cast<size_t>(ray.window));
        if (hwnd && inputBlockedBy(hwnd)) noticeBlockedInput(hwnd, true);
    } else {
        // An administrator window in front makes Windows drop all our input, wherever it points: hand the
        // foreground to the window under the laser (Windows allows that), unless that's the blocker itself.
        const HWND front = GetForegroundWindow();
        if (front && inputBlockedBy(front)) {
            const HWND target = topLevelAt({std::lround(ray.pixelX), std::lround(ray.pixelY)});
            if (target && target != front && !inputBlockedBy(target)) {
                const bool ok = focusWindow(target);
                LOG("pointer: \"%ls\" runs as administrator and blocked input; %ls \"%ls\"", windowTitle(front).c_str(),
                    ok ? L"switched to" : L"couldn't switch to", windowTitle(target).c_str());
            }
        }
    }
    const HWND front = GetForegroundWindow();
    if (front && inputBlockedBy(front)) {
        const HWND under = topLevelAt({std::lround(ray.pixelX), std::lround(ray.pixelY)});
        noticeBlockedInput(front, under == front);
    }
}

void Overlay::noticeBlockedInput(HWND blocker, bool targetIsBlocker) {
    std::wstring title = windowTitle(blocker);
    if (title.empty()) title = L"A window";
    m_noticeState.title = L"“" + title + L"” runs as administrator";
    m_noticeState.detail =
        targetIsBlocker
            ? L"Windows doesn't let the overlay click or type in it. Use your mouse and keyboard for it, or click "
              L"another window first."
            : L"Windows blocks the overlay's mouse and keyboard while it's in front, and wouldn't switch away. Click "
              L"another window with your mouse, or press Alt+Tab.";
    if (m_frameNow >= m_noticeUntil) LOG("notice: %ls", m_noticeState.title.c_str());
    m_noticeUntil = m_frameNow + 6.0;
}

void Overlay::returnFocusToGame() {
    const HWND target = m_focusReturn;
    m_focusReturn = nullptr;
    if (!target || m_otherAppPid == 0 || !IsWindow(target) || GetForegroundWindow() == target) return;
    const bool ok = focusWindow(target);
    LOG("windows: keyboard back to \"%ls\"%s", windowTitle(target).c_str(), ok ? "" : " (Windows refused)");
}

// ---- Actions ---------------------------------------------------------------------------------------------

void Overlay::toggleRecording() {
    const auto state = m_recorder.state();
    if (m_pendingRecord) {
        m_pendingRecord.reset();  // pressed again before it started
    } else if (state == Recorder::State::Idle) {
        RecorderOptions options;
        options.capture = captureSettings();  // Pimax Play's Capture settings, read fresh each time
        requestRecording(options);
    } else if (state == Recorder::State::Recording || state == Recorder::State::Starting) {
        m_recorder.stop();
    }
}

void Overlay::requestScreenshot() {
    if (m_pendingShot || m_screenshot.busy()) return;
    m_pendingShot = true;
    m_pendingSince = -1;
}

void Overlay::requestRecording(const RecorderOptions& options) {
    if (m_pendingRecord || m_recorder.state() != Recorder::State::Idle) return;
    m_pendingRecord = options;
    m_pendingSince = -1;
}

// See the capture rule in overlay.h: the toolkit captures right away, so it starts only after a few frames
// went out in record mode. Without an eye buffer (or if it never comes) it starts anyway after a moment:
// the capture then shows Pimax's misplaced quads, but it isn't lost.
void Overlay::startPendingCapture(double now) {
    if (!m_pendingShot && !m_pendingRecord) return;
    if (m_pendingSince < 0) m_pendingSince = now;
    constexpr int kSettleFrames = 4;
    const bool ready = m_recordModeFrames > kSettleFrames || (m_contentLayerTried && !m_contentLayerOk) || now - m_pendingSince > 2.0;
    if (!ready) return;
    if (m_recordModeFrames <= kSettleFrames) LOG("capture: starting without the eye buffer settled (%d frames)", m_recordModeFrames);
    if (m_pendingShot) {
        m_pendingShot = false;
        m_screenshot.capture(captureSettings());
    }
    if (m_pendingRecord) {
        m_recorder.start(*m_pendingRecord);
        m_pendingRecord.reset();
    }
}

void Overlay::setAudioDefault(bool output, int index) {
    const auto& devices = output ? m_audio.outputs() : m_audio.inputs();
    if (index < 0 || index >= static_cast<int>(devices.size())) return;
    // Remember what Windows had before PVRBetterOverlay's first change, so it can be put back later.
    if (m_settings.audioRestore.empty()) {
        m_settings.audioRestore = m_audio.defaults();
        m_settings.save(m_settingsPath);
        LOG("audio: saved previous defaults for restore");
    }
    m_audio.setDefault(output, devices[index].id);
}

void Overlay::refreshHeadsetVolume() {
    // The runtime knows which Windows playback device is the headset's (DisplayPort audio or AirLink).
    char id[512] = {};
    pvr_getTrackedDeviceStringProperty(m_session, pvrTrackedDevice_HMD, pvrTrackedDeviceProp_Audio_PlaybackDeviceId_String, id,
                                       sizeof id - 1);
    m_headsetVolume.refresh(std::wstring(id, id + std::strlen(id)));
}

void Overlay::restoreAudio() {
    if (m_settings.audioRestore.empty()) return;
    m_audio.restore(m_settings.audioRestore);
    m_settings.audioRestore = {};
    m_settings.save(m_settingsPath);
}

// ---- UI interaction --------------------------------------------------------------------------------------

void Overlay::updateUi(const PanelTarget& sheet, const pvrInputState& input, const pvrPosef& head, float dt,
                       double now) {
    // Start a press: any hand pulling its trigger on a UI element.
    for (int h = 0; h < 2; ++h) {
        const HandRay& r = m_pointer.ray(h);
        if (!r.triggerPressed || !r.onPanel) continue;
        if (r.panelId == kToolbarId && m_panelHand < 0) {
            const PanelElement element = m_panel.hitTest(r.panelU, r.panelV);
            if (element == PanelElement::None) continue;
            m_panelHand = h;
            m_panelPressed = element;
            pulse(h);
        } else if (r.panelId == kSheetId && m_sheetHand < 0) {
            SettingsHit hit;
            if (m_sheetShown == Sheet::Windows) {
                const WindowsHit wh = m_windowsPanel.hitTest(r.panelU, r.panelV, windowsState());
                if (wh.control == WindowsControl::None) continue;
                m_sheetHand = h;
                m_windowsPressed = wh;
                pulse(h);
                continue;
            }
            if (m_sheetShown == Sheet::Picker) {
                const PickerHit ph = m_pickerPanel.hitTest(r.panelU, r.panelV, pickerState(), m_browser.listing(), m_browser.places());
                if (ph.control == PickerControl::None) continue;
                m_sheetHand = h;
                m_pickerPressed = ph;
                pulse(h);
                continue;
            }
            if (m_sheetShown == Sheet::Widgets) {
                const WidgetsHit wh = m_widgetsPanel.hitTest(r.panelU, r.panelV, widgetsState());
                if (wh.control == WidgetsControl::None) continue;
                m_sheetHand = h;
                m_widgetsPressed = wh;
                pulse(h);
                continue;
            }
            if (m_sheetShown == Sheet::Games) {
                const int tile = m_gamesPanel.hitTest(r.panelU, r.panelV, m_gamesScroll, m_gameList.size());
                if (tile != GamesPanel::kNone) hit = {SettingsControl::None, tile};
            } else {
                hit = m_settingsPanel.hitTest(r.panelU, r.panelV, settingsState());
            }
            if (hit.control == SettingsControl::None && hit.index == -1) continue;
            m_sheetHand = h;
            m_sheetPressed = hit;
            pulse(h);
        }
    }

    // Toolbar: buttons fire on release, and only if still pointed at.
    if (m_panelHand >= 0) {
        const HandRay& r = m_pointer.ray(m_panelHand);
        if (r.triggerReleased || !r.pressed) {
            const bool stillOn = r.onPanel && r.panelId == kToolbarId && m_panel.hitTest(r.panelU, r.panelV) == m_panelPressed;
            if (stillOn) {
                switch (m_panelPressed) {
                    case PanelElement::Games: openSheet(m_sheet == Sheet::Games ? Sheet::None : Sheet::Games); break;
                    case PanelElement::Theater: setTheater(!m_theater); break;
                    case PanelElement::Passthrough: togglePassthrough(); break;
                    case PanelElement::Keyboard: setKeyboardOpen(!m_keyboardOpen); break;
                    case PanelElement::Screenshot:
                        m_devQuietShot = false;
                        requestScreenshot();
                        break;
                    case PanelElement::Record: toggleRecording(); break;
                    case PanelElement::Calibrate:
                        openSheet(Sheet::None);
                        launchRoomSetup();
                        break;
                    case PanelElement::Windows: openSheet(m_sheet == Sheet::Windows ? Sheet::None : Sheet::Windows); break;
                    case PanelElement::Widgets: openSheet(m_sheet == Sheet::Widgets ? Sheet::None : Sheet::Widgets); break;
                    case PanelElement::Settings:
                        if (m_settingsTab == SettingsTab::Game) setSettingsTab(SettingsTab::Quality);
                        openSheet(m_sheet == Sheet::Settings ? Sheet::None : Sheet::Settings);
                        break;
                    default: break;
                }
            }
            m_panelHand = -1;
            m_panelPressed = PanelElement::None;
        }
    }

    if (m_sheetHand >= 0) {
        const HandRay& r = m_pointer.ray(m_sheetHand);
        if (m_sheetShown == Sheet::Windows) {
            if (r.triggerReleased || !r.pressed) {
                const WindowsHit pressed = m_windowsPressed;
                const bool stillOn = r.onPanel && r.panelId == kSheetId &&
                                     m_windowsPanel.hitTest(r.panelU, r.panelV, windowsState()) == pressed;
                m_sheetHand = -1;
                m_windowsPressed = {};
                if (stillOn) activateWindows(pressed);
            }
        } else if (m_sheetShown == Sheet::Picker) {
            if (r.triggerReleased || !r.pressed) {
                const PickerHit pressed = m_pickerPressed;
                const bool stillOn = r.onPanel && r.panelId == kSheetId && pressed.control != PickerControl::None &&
                                     m_pickerPanel.hitTest(r.panelU, r.panelV, pickerState(), m_browser.listing(),
                                                           m_browser.places()) == pressed;
                m_sheetHand = -1;
                m_pickerPressed = {};
                if (stillOn) activatePicker(pressed);
            }
        } else if (m_sheetShown == Sheet::Widgets) {
            if (r.triggerReleased || !r.pressed) {
                const WidgetsHit pressed = m_widgetsPressed;
                const bool stillOn = r.onPanel && r.panelId == kSheetId &&
                                     m_widgetsPanel.hitTest(r.panelU, r.panelV, widgetsState()) == pressed;
                m_sheetHand = -1;
                m_widgetsPressed = {};
                if (stillOn) activateWidgets(pressed);
            }
        } else if (m_sheetShown == Sheet::Games) {
            // Games: tiles and Close fire on release.
            if (r.triggerReleased || !r.pressed) {
                const int pressed = m_sheetPressed.index;
                const bool stillOn = r.onPanel && r.panelId == kSheetId &&
                                     m_gamesPanel.hitTest(r.panelU, r.panelV, m_gamesScroll, m_gameList.size()) == pressed;
                if (stillOn && pressed == GamesPanel::kClose) {
                    openSheet(Sheet::None);
                } else if (stillOn && GamesPanel::isGear(pressed)) {
                    openGameSettings(static_cast<size_t>(GamesPanel::gearTile(pressed)));
                } else if (stillOn && pressed >= 0 && pressed < static_cast<int>(m_gameList.size())) {
                    const Game& game = m_gameList[pressed];
                    LOG("launching %ls (%ls)", game.name.c_str(), game.id.c_str());
                    m_games.launch(game.id);
                    openSheet(Sheet::None);
                }
                m_sheetHand = -1;
                m_sheetPressed = {};
            }
        } else {
            // Settings: sliders follow the ray across the sheet's plane while held (even past its edges).
            const SettingsControl c = m_sheetPressed.control;
            const bool isSlider = SettingsPanel::isSlider(c);
            float t, u, v;
            if (isSlider && r.tracked && rayQuad(r.origin, r.dir, sheet.pose, sheet.widthM, sheet.heightM, t, u, v)) {
                const float value = m_settingsPanel.sliderValueAt(u, m_settingsTab);
                switch (c) {
                    case SettingsControl::SizeSlider: setPrimaryWidth(sliderToSize(value), now); break;
                    case SettingsControl::DistanceSlider:
                        setDistance(kMinDistanceM + value * (kMaxDistanceM - kMinDistanceM), now);
                        break;
                    case SettingsControl::Brightness: {
                        const int b = static_cast<int>(std::lround(value * 100));
                        if (b != m_quality.state().brightness) m_quality.setBrightness(b);
                        break;
                    }
                    case SettingsControl::LocalDimming: {
                        const float d = std::round(value * 10) / 10;
                        if (std::fabs(d - m_quality.state().dimming) > 0.001f) m_quality.setLocalDimming(d);
                        break;
                    }
                    case SettingsControl::HeadsetVolume: {
                        const float level = std::round(value * 100) / 100;
                        if (std::fabs(level - m_headsetVolume.level()) > 0.001f || m_headsetVolume.muted()) {
                            m_headsetVolume.setLevel(level);
                        }
                        break;
                    }
                    case SettingsControl::RenderRate: {
                        const float q = std::round((kMinQuality + value * (kMaxQuality - kMinQuality)) * 20.0f) / 20.0f;
                        const QualityState qs = m_quality.state();
                        if (std::fabs(q - qs.renderRate) > 0.001f || qs.renderLevel != pimax::kRenderCustom) {
                            m_quality.setRenderRate(q);
                        }
                        break;
                    }
                    case SettingsControl::GameRenderRate: {
                        const float q = std::round((kMinQuality + value * (kMaxQuality - kMinQuality)) * 20.0f) / 20.0f;
                        if (std::fabs(q - m_quality.game().renderRate) > 0.001f) m_quality.setGameRenderRate(q);
                        break;
                    }
                    case SettingsControl::RecBitrate: setRecordBitrate(value); break;  // saved on release
                    default: break;
                }
            }
            if (r.triggerReleased || !r.pressed) {
                if (c == SettingsControl::RecBitrate) changeCapture("videoRecordBitrate", std::to_string(m_capture.bitrateMbps));
                const bool stillOn = r.onPanel && r.panelId == kSheetId &&
                                     m_settingsPanel.hitTest(r.panelU, r.panelV, settingsState()) == m_sheetPressed;
                if (stillOn && !isSlider) activateSetting(m_sheetPressed, head, now);
                m_sheetHand = -1;
                m_sheetPressed = {};
            }
        }
    }

    // Stick scrolls the games grid while pointing at it.
    if (sheet.enabled && m_sheetShown == Sheet::Games) {
        float scroll = 0;
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.onPanel && r.panelId == kSheetId) {
                const float y = input.JoyStick[h].y;
                if (std::fabs(y) > 0.2f) scroll -= y * 1400.0f * dt;
            }
        }
        m_gamesScroll = std::clamp(m_gamesScroll + scroll, 0.0f, m_gamesPanel.maxScroll(m_gameList.size()));
    }
    // ...the Widgets sheet's lists...
    if (sheet.enabled && m_sheetShown == Sheet::Widgets) {
        float scroll = 0;
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.onPanel && r.panelId == kSheetId) {
                const float y = input.JoyStick[h].y;
                if (std::fabs(y) > 0.2f) scroll -= y * 1000.0f * dt;
            }
        }
        if (scroll != 0) m_widgetsScroll = std::clamp(m_widgetsScroll + scroll, 0.0f, WidgetsPanel::maxScroll(widgetsState()));
    }
    // ...the Windows sheet's lists...
    if (sheet.enabled && m_sheetShown == Sheet::Windows) {
        float scroll = 0;
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.onPanel && r.panelId == kSheetId) {
                const float y = input.JoyStick[h].y;
                if (std::fabs(y) > 0.2f) scroll -= y * 1000.0f * dt;
            }
        }
        if (scroll != 0) m_windowsScroll = std::clamp(m_windowsScroll + scroll, 0.0f, WindowsPanel::maxScroll(windowsState()));
    }
    // ...the file picker's folder, or its sidebar...
    if (sheet.enabled && m_sheetShown == Sheet::Picker) {
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            const float y = input.JoyStick[h].y;
            if (!r.onPanel || r.panelId != kSheetId || std::fabs(y) <= 0.2f) continue;
            (PickerPanel::onSidebar(r.panelU) ? m_pickerPlaceScroll : m_pickerScroll) -= y * 1400.0f * dt;
        }
        m_pickerScroll = std::clamp(m_pickerScroll, 0.0f, PickerPanel::maxScroll(m_browser.listing().entries.size()));
        m_pickerPlaceScroll = std::clamp(m_pickerPlaceScroll, 0.0f, PickerPanel::maxPlaceScroll(m_browser.places().size()));
    }
    // ...the Settings sidebar...
    const bool settingsOpen = sheet.enabled && m_sheetShown == Sheet::Settings;
    if (settingsOpen) {
        float scroll = 0;
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.onPanel && r.panelId == kSheetId && SettingsPanel::onSidebar(r.panelU, m_settingsTab)) {
                const float y = input.JoyStick[h].y;
                if (std::fabs(y) > 0.2f) scroll -= y * 1000.0f * dt;
            }
        }
        if (scroll != 0) m_tabScroll = std::clamp(m_tabScroll + scroll, 0.0f, SettingsPanel::maxTabScroll());
    }
    // ...the Tips page...
    if (settingsOpen && m_settingsTab == SettingsTab::Tips) {
        float scroll = 0;
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.onPanel && r.panelId == kSheetId && !SettingsPanel::onSidebar(r.panelU, m_settingsTab)) {
                const float y = input.JoyStick[h].y;
                if (std::fabs(y) > 0.2f) scroll -= y * 1000.0f * dt;
            }
        }
        if (scroll != 0) m_tipsScroll = std::clamp(m_tipsScroll + scroll, 0.0f, m_settingsPanel.maxTipsScroll());
    }
    // ...the release notes on the Updates tab...
    if (settingsOpen && m_settingsTab == SettingsTab::Updates) {
        float scroll = 0;
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.onPanel && r.panelId == kSheetId && !SettingsPanel::onSidebar(r.panelU, m_settingsTab)) {
                const float y = input.JoyStick[h].y;
                if (std::fabs(y) > 0.2f) scroll -= y * 1000.0f * dt;
            }
        }
        if (scroll != 0) m_notesScroll = std::clamp(m_notesScroll + scroll, 0.0f, m_settingsPanel.maxNotesScroll());
    }
    // ...and the profile list.
    if (settingsOpen && m_settingsTab == SettingsTab::Quality && m_qualityView == QualityView::Profiles) {
        float scroll = 0;
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.onPanel && r.panelId == kSheetId && !SettingsPanel::onSidebar(r.panelU, m_settingsTab)) {
                const float y = input.JoyStick[h].y;
                if (std::fabs(y) > 0.2f) scroll -= y * 1000.0f * dt;
            }
        }
        m_profileScroll = std::clamp(m_profileScroll + scroll, 0.0f,
                                     SettingsPanel::maxProfileScroll(m_quality.state().profiles.size()));
    }

    // Pimax settings can change in Pimax EVO meanwhile; follow them while they're on screen (not mid-drag).
    if (settingsOpen && (m_settingsTab == SettingsTab::Headset || m_settingsTab == SettingsTab::Quality) &&
        now >= m_nextQualityRefresh && m_sheetHand < 0) {
        if (m_nextQualityRefresh != 0) m_quality.refresh();
        m_nextQualityRefresh = now + 3.0;
    }

    // The volume can change elsewhere too (Windows flyout, a game); follow it while it's on screen.
    if (sheet.enabled && m_sheetShown == Sheet::Settings && m_settingsTab == SettingsTab::Headset && now >= m_nextVolumeRefresh &&
        m_sheetPressed.control != SettingsControl::HeadsetVolume) {
        refreshHeadsetVolume();
        m_nextVolumeRefresh = now + 1.0;
    }

    // Keep the audio lists current while they're on screen (devices come and go).
    if (sheet.enabled && m_sheetShown == Sheet::Settings && m_settingsTab == SettingsTab::Audio && now >= m_nextAudioRefresh) {
        m_audio.refresh();
        m_nextAudioRefresh = now + 2.0;
    }
}

bool Overlay::canSwipeFrom(int key) const {
    return m_settings.swipeTyping && !m_keys.capturing() && !m_keys.shortcutDown() && m_swipeTyper.isLetter(key) &&
           !m_keys.isLatched(key);
}

void Overlay::pressLetter(int hand, int key, double now) {
    if (!m_keys.isLatched(key)) beforeKey(key);  // else the press only lets go of it
    m_keys.setHandKey(hand, key, now);
    m_keyPressedAt[hand] = now;
}

void Overlay::forgetTyped() {
    m_autoSpace.reset();
    m_swiped = m_rejected = {};
    m_offeredWord.clear();
}

void Overlay::beforeKey(int key) {
    if (!m_settings.swipeTyping) return;
    const KeyDef& k = keyboardKeys()[key];
    if (k.kind != KeyKind::Normal) return;  // Shift and Caps Lock type nothing
    const HWND front = GetForegroundWindow();
    if (front != m_typedWindow) forgetTyped();
    m_typedWindow = front;
    if (m_keys.capturing() || m_keys.shortcutDown()) {
        forgetTyped();
        return;
    }
    if (k.vk == VK_BACK) {
        if (m_swiped.typed.empty()) {
            m_autoSpace.backspace();
            return;
        }
        // Right after a swiped word: the whole word goes, its last letter with the key itself.
        m_keys.replaceText(m_swiped.typed.size() - 1, {});
        m_autoSpace.replaceWord(m_swiped.typed.size(), {});
        m_rejected = std::move(m_swiped);
        m_swiped = {};
        return;
    }
    wchar_t buf[8] = {};
    int n = 0;
    if (!k.icon && (!k.label || k.vk == VK_SPACE)) {
        BYTE state[256] = {};
        if (m_keys.shiftDown()) state[VK_SHIFT] = 0x80;
        if (m_capsOn) state[VK_CAPITAL] = 0x01;
        const HKL hkl = reinterpret_cast<HKL>(m_keyboardLayout);
        // Flag 4: leave the thread's dead-key state alone.
        n = ToUnicodeEx(k.vk, MapVirtualKeyExW(k.vk, MAPVK_VK_TO_VSC, hkl), state, buf, 8, 4, hkl);
    }
    if (n != 1) {
        forgetTyped();  // arrows, Enter, Tab: the caret is somewhere else now
        return;
    }
    if (m_autoSpace.character(buf[0])) m_keys.typeText(L" ");
    m_swiped = {};
    if (buf[0] != L' ') return;
    // A word typed key by key is done. Only a space says so: Enter would also offer passwords.
    m_offeredWord.clear();
    const std::wstring word = m_autoSpace.lastWord();
    if (word.size() >= 2) {
        learnFrom(word);
        m_swipeTyper.check(word, front);
    }
    m_rejected = {};
}

void Overlay::learnFrom(const std::wstring& word) {
    // Only a word the deleted swipe could have been: anything else is the user changing their mind.
    if (m_rejected.typed.empty()) return;
    const std::wstring lower = swipeLower(word);
    for (const std::wstring& w : m_rejected.words) {
        if (swipeLower(w) != lower) continue;
        m_swipeTyper.correct(word, m_rejected.typed);
        return;
    }
}

void Overlay::takeSwipeResults(double now) {
    if (!m_swiped.typed.empty() || !m_offeredWord.empty()) {
        if (GetForegroundWindow() != m_typedWindow) {
            forgetTyped();
        } else if (now > m_choicesUntil) {
            // Long enough for the caret to have moved without us noticing: don't delete anything anymore.
            m_swiped = {};
            m_offeredWord.clear();
        }
    }
    SwipeTyper::Result result;
    while (m_swipeTyper.poll(result)) {
        // The word was for the window that was in front when it was drawn.
        const HWND front = GetForegroundWindow();
        if (!m_keyboardOpen || !m_visible || m_keys.capturing() || front != result.target) continue;
        if (!result.unknown.empty()) {
            if (front == m_typedWindow && m_swiped.typed.empty()) {
                m_offeredWord = std::move(result.unknown);
                m_choicesUntil = now + kOfferSeconds;
            }
            continue;
        }
        if (result.words.empty()) continue;
        if (front != m_typedWindow) forgetTyped();
        m_typedWindow = front;
        const std::wstring word = result.words.front();
        learnFrom(word);
        m_rejected = {};
        m_offeredWord.clear();
        m_keys.typeText(m_autoSpace.word(word) ? L" " + word : word);
        m_swiped = {word, std::move(result.words)};
        m_choicesUntil = now + kChoicesSeconds;
    }
}

std::vector<std::wstring> Overlay::swipeChoices() const {
    // Not while Ctrl, Alt or Win is down: that's for the function keys under them.
    if (!m_settings.swipeTyping || m_keys.capturing() || m_keys.shortcutDown()) return {};
    if (!m_offeredWord.empty()) return {L"+ Add \u201C" + m_offeredWord + L"\u201D"};
    if (m_swiped.words.size() < 2) return {};
    const size_t count = std::min(m_swiped.words.size(), KeyboardPanel::kMaxChoices);
    return {m_swiped.words.begin(), m_swiped.words.begin() + count};
}

void Overlay::pickSwipeChoice(size_t index, double now) {
    if (!m_offeredWord.empty()) {
        m_swipeTyper.addWord(m_offeredWord);
        m_offeredWord.clear();
        return;
    }
    if (index >= m_swiped.words.size() || GetForegroundWindow() != m_typedWindow) return;
    const std::wstring word = m_swiped.words[index];
    if (word == m_swiped.typed) {
        m_swiped = {};  // it's right: the function keys come back
        return;
    }
    m_keys.replaceText(m_swiped.typed.size(), word);
    m_autoSpace.replaceWord(m_swiped.typed.size(), word);
    m_swipeTyper.correct(word, m_swiped.typed);
    m_swiped.typed = word;
    m_choicesUntil = now + kChoicesSeconds;
}

void Overlay::updateKeyboardInput(const PanelTarget& keyboard, const pvrInputState& input, double now) {
    takeSwipeResults(now);
    // Trigger on a key: down while the trigger is held. Stick click on a key: latch it / let it go.
    for (int h = 0; h < 2; ++h) {
        const HandRay& r = m_pointer.ray(h);
        const bool stick = (input.HandButtons[h] & pvrButton_JoyStick) != 0;
        const bool stickPressed = stick && !m_stickDown[h];
        m_stickDown[h] = stick;

        const bool onKeyboard = keyboard.enabled && r.onPanel && r.panelId == kKeyboardId;
        const size_t choices = onKeyboard ? swipeChoices().size() : 0;
        const int choice = onKeyboard ? KeyboardPanel::choiceAt(r.panelU, r.panelV, choices) : -1;
        const int key = onKeyboard && choice < 0 ? m_keyboardPanel.hitTest(r.panelU, r.panelV) : -1;
        const KeyKind kind = key >= 0 ? keyboardKeys()[key].kind : KeyKind::Normal;
        const bool actionKey = kind == KeyKind::Hide || kind == KeyKind::Language;

        // A click anywhere else may move the caret.
        if (r.triggerPressed && !onKeyboard) forgetTyped();
        if (SwipeGesture& swipe = m_swipe[h]; swipe.active()) {
            const int first = swipe.key();
            if (r.triggerReleased) {
                if (swipe.finish(now) == SwipeGesture::Result::Swipe) {
                    m_swipeTyper.submit({swipe.path(), GetForegroundWindow(), m_keys.shiftDown(), m_capsOn, m_autoSpace.lastWord(),
                                         m_rejected.typed});
                } else {
                    pressLetter(h, first, now);
                    m_keys.releaseHand(h, first, now);
                }
                pulse(h);
            } else if (!r.pressed) {
                swipe.cancel();  // the controller was lost
            } else if (onKeyboard && swipe.move(KeyboardPanel::keyPoint(r.panelU, r.panelV), now)) {
                swipe.cancel();
                pressLetter(h, first, now);
            }
            continue;
        }

        if (r.triggerPressed && choice >= 0) {
            pickSwipeChoice(static_cast<size_t>(choice), now);
            pulse(h);
            continue;
        }

        if (r.triggerPressed && key >= 0) {
            pulse(h);
            if (kind == KeyKind::Hide) {
                setKeyboardOpen(false);
                continue;
            }
            if (kind == KeyKind::Language) {
                m_keys.switchLanguage();
                m_nextKeyboardLayoutCheck = now + 0.15;  // show the new language soon
                continue;
            }
            if (canSwipeFrom(key)) {
                m_swipe[h].begin(key, KeyboardPanel::keyPoint(r.panelU, r.panelV), now);
            } else {
                pressLetter(h, key, now);
            }
            if (const HWND front = GetForegroundWindow(); front && inputBlockedBy(front)) noticeBlockedInput(front, true);
        } else if (m_keys.handKey(h) >= 0 && (r.triggerReleased || !r.pressed)) {
            // Let go wherever the laser is by then, like lifting a finger; let go of a modifier over
            // another key and that key is typed with it (one-shot Shift).
            const KeyDef& held = keyboardKeys()[m_keys.handKey(h)];
            if (held.kind == KeyKind::Modifier && r.triggerReleased && key >= 0 && key != m_keys.handKey(h)) beforeKey(key);
            // Backspace repeats while held: no telling how much is left.
            if (held.vk == VK_BACK && now - m_keyPressedAt[h] > 0.5) forgetTyped();
            if (m_keys.releaseHand(h, r.triggerReleased ? key : -1, now)) pulse(h);
        }
        if (stickPressed && key >= 0 && !actionKey) {
            if (kind == KeyKind::Normal) forgetTyped();
            m_keys.toggleLatch(key);
            pulse(h);
        }
    }
    m_keys.update(now);
}

void Overlay::activateSetting(const SettingsHit& hit, const pvrPosef& head, double now) {
    const QualityState q = m_quality.state();
    const GameQuality g = m_quality.game();
    switch (hit.control) {
        case SettingsControl::TabDisplay: setSettingsTab(SettingsTab::Display); break;
        case SettingsControl::TabHeadset: setSettingsTab(SettingsTab::Headset); break;
        case SettingsControl::TabQuality: setSettingsTab(SettingsTab::Quality); break;
        case SettingsControl::TabAudio: setSettingsTab(SettingsTab::Audio); break;
        case SettingsControl::TabUpdates: setSettingsTab(SettingsTab::Updates); break;
        case SettingsControl::TabTips: setSettingsTab(SettingsTab::Tips); break;
        case SettingsControl::TabOverlay: setSettingsTab(SettingsTab::Overlay); break;
        case SettingsControl::TabShortcuts: setSettingsTab(SettingsTab::Shortcuts); break;
        case SettingsControl::TabRecording: setSettingsTab(SettingsTab::Recording); break;
        case SettingsControl::RecResolution:
        case SettingsControl::RecAspect:
        case SettingsControl::RecEye:
        case SettingsControl::RecFps:
        case SettingsControl::RecMic:
        case SettingsControl::RecWatermark:
        case SettingsControl::ShotEye:
        case SettingsControl::ShotFormat: activateRecordingSetting(hit); break;
        case SettingsControl::AutoRepair:
            m_settings.autoRepair = !m_settings.autoRepair;
            m_settings.save(m_settingsPath);
            LOG("repair after Pimax Play updates %s", m_settings.autoRepair ? "on" : "off");
            break;
        case SettingsControl::HandsFree:
            m_settings.handsFree = !m_settings.handsFree;
            m_settings.save(m_settingsPath);
            LOG("hands-free mode %s (headset buttons capacity %d)", m_settings.handsFree ? "on" : "off",
                pvr_getIntConfig(m_session, "hmd_buttons_capacity", -1));
            break;
        case SettingsControl::SwipeTyping:
            m_settings.swipeTyping = !m_settings.swipeTyping;
            m_settings.save(m_settingsPath);
            m_nextKeyboardLayoutCheck = 0;  // loads the words
            LOG("swipe typing %s", m_settings.swipeTyping ? "on" : "off");
            break;
        case SettingsControl::ScreensToView:
            m_settings.screensToView = !m_settings.screensToView;
            m_settings.save(m_settingsPath);
            LOG("screens to you %s", m_settings.screensToView ? "on" : "off");
            break;
        case SettingsControl::ShortcutField: {
            shortcutFieldClicked({}, hit.index / 2, hit.index % 2, now);
            break;
        }
        case SettingsControl::ShortcutClear: clearShortcut({}, hit.index / 2, hit.index % 2); break;
        case SettingsControl::HeadsetMute:
            m_headsetVolume.setMuted(!m_headsetVolume.muted());
            LOG("audio: headset %s", m_headsetVolume.muted() ? "muted" : "unmuted");
            break;
        // Quality tab
        case SettingsControl::ProfileOpen: setQualityView(QualityView::Profiles); break;
        case SettingsControl::ProfileBack: setQualityView(QualityView::Main); break;
        case SettingsControl::ProfileNew: setQualityView(QualityView::NewProfile); break;
        case SettingsControl::ProfileSave:
            // EVO's Default profile can't be overwritten: save the changes as a new profile instead.
            if (q.currentIsDefault()) {
                setQualityView(QualityView::NewProfile);
            } else {
                LOG("profile: saving %s", q.currentId.c_str());
                m_quality.saveProfile();
            }
            break;
        case SettingsControl::ProfileRevert:
            LOG("profile: reverting %s", q.currentId.c_str());
            m_quality.revertProfile();
            break;
        case SettingsControl::ProfileItem: chooseProfile(hit.index); break;
        case SettingsControl::ProfileDelete:
            // EVO keeps the Default profile and the active one; the list only offers the others.
            if (hit.index >= 0 && hit.index < static_cast<int>(q.profiles.size()) && !q.profiles[hit.index].isDefault() &&
                q.profiles[hit.index].id != q.currentId) {
                m_deleteProfileId = q.profiles[hit.index].id;
                m_confirmProfileId.clear();
            }
            break;
        case SettingsControl::ProfileConfirm:
            if (!m_deleteProfileId.empty()) {
                LOG("profile: deleting %s", m_deleteProfileId.c_str());
                m_quality.deleteProfile(m_deleteProfileId);
                m_deleteProfileId.clear();
                break;
            }
            for (int i = 0; i < static_cast<int>(q.profiles.size()); ++i) {
                if (q.profiles[i].id == m_confirmProfileId) chooseProfile(i);
            }
            break;
        case SettingsControl::ProfileCancel:
            m_confirmProfileId.clear();
            m_deleteProfileId.clear();
            break;
        case SettingsControl::NameChip: {
            const auto chips = settingsState().nameChips;
            if (hit.index >= 0 && hit.index < static_cast<int>(chips.size())) {
                m_newName = chips[hit.index];
                m_newNameError = false;
            }
            break;
        }
        case SettingsControl::NameCreate: createProfileFromName(); break;
        case SettingsControl::NameCancel: setQualityView(QualityView::Main); break;
        case SettingsControl::QuadViews: {
            const auto& options = pimax::quadViewsOptions();
            if (hit.index >= 0 && hit.index < static_cast<int>(options.size())) m_quality.setQuadViews(options[hit.index].value);
            break;
        }
        case SettingsControl::CenterRendering: {
            const auto& options = pimax::centerRenderingOptions();
            if (hit.index >= 0 && hit.index < static_cast<int>(options.size())) {
                m_quality.setCenterRendering(options[hit.index].value);
            }
            break;
        }
        case SettingsControl::SmartSmoothing: m_quality.setSmartSmoothing(!q.smartSmoothing); break;
        // A game's settings
        case SettingsControl::GameBack: {
            const float scroll = m_gamesScroll;
            openSheet(Sheet::Games);
            m_gamesScroll = scroll;
            setSettingsTab(SettingsTab::Quality);
            break;
        }
        case SettingsControl::GameRender: {
            const auto& options = pimax::renderPresetOptions();
            if (hit.index >= 0 && hit.index < static_cast<int>(options.size())) {
                m_quality.setGameRenderLevel(options[hit.index].value);
            }
            break;
        }
        case SettingsControl::GameQuadViews: {
            const auto& options = pimax::quadViewsOptions();
            if (hit.index >= 0 && hit.index < static_cast<int>(options.size())) {
                m_quality.setGameQuadViews(options[hit.index].value);
            }
            break;
        }
        case SettingsControl::GameCenterRendering: {
            const auto& options = pimax::centerRenderingOptions();
            if (hit.index >= 0 && hit.index < static_cast<int>(options.size())) {
                m_quality.setGameCenterRendering(options[hit.index].value);
            }
            break;
        }
        case SettingsControl::GameSmoothing: m_quality.setGameSmartSmoothing(!g.smartSmoothing); break;
        case SettingsControl::GameHalfRate: m_quality.setGameHalfRate(!g.halfRate); break;
        case SettingsControl::GameReset:
            LOG("game settings: reset %ls", m_gameSettingsId.c_str());
            m_quality.resetGame();
            break;
        case SettingsControl::GamePlay:
            LOG("launching %ls (%ls)", m_gameSettingsName.c_str(), m_gameSettingsId.c_str());
            m_games.launch(m_gameSettingsId);
            openSheet(Sheet::None);
            break;
        case SettingsControl::Close: openSheet(Sheet::None); break;
        case SettingsControl::Curved:
        case SettingsControl::Flat:
            m_settings.layout.curved = hit.control == SettingsControl::Curved;
            m_settingsDirtyAt = now;
            break;
        case SettingsControl::Environment:
            m_settings.environment = !m_settings.environment;
            m_settingsDirtyAt = now;
            break;
        case SettingsControl::BackgroundScenery:
            showPicture(false);
            m_settingsDirtyAt = now;
            break;
        case SettingsControl::BackgroundPicture:
            if (m_settings.background.empty()) {
                if (!m_background.choosing()) openPicker();
            } else if (!m_background.srv() || !m_settings.environment) {
                showPicture(true);
                m_settingsDirtyAt = now;
            }
            break;
        case SettingsControl::BackgroundChoose: openPicker(); break;
        case SettingsControl::Clock12:
            m_settings.clock = clock12() ? L"24" : L"12";
            m_settingsDirtyAt = now;
            break;
        case SettingsControl::Recenter: recenter(head); break;
        case SettingsControl::RoomSetup:
            openSheet(Sheet::None);
            launchRoomSetup();
            break;
        case SettingsControl::AudioOutput: setAudioDefault(true, hit.index); break;
        case SettingsControl::AudioInput: setAudioDefault(false, hit.index); break;
        case SettingsControl::AudioRestore: restoreAudio(); break;
        case SettingsControl::UpdateCheck: m_updater.checkNow(); break;
        case SettingsControl::UpdateInstall: m_updater.install(); break;
        case SettingsControl::UpdateSkip: {
            const std::string latest = m_updater.status().latest;
            m_settings.updateSkipped = std::wstring(latest.begin(), latest.end());
            m_settings.save(m_settingsPath);
            LOG("update: skipping version %s", latest.c_str());
            break;
        }
        case SettingsControl::UpdateOpenPage: {
            // Opens on the desktop, which is right there on the screens.
            const std::wstring url = m_updater.releasePage();
            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case SettingsControl::UpdateAuto:
            m_settings.updateCheck = !m_settings.updateCheck;
            m_settings.save(m_settingsPath);
            break;
        default: break;
    }
}

// ---- UI state for drawing --------------------------------------------------------------------------------

Panel::State Overlay::panelState() const {
    Panel::State s;
    // Hover follows the active hand first, then the other one.
    for (int pass = 0; pass < 2 && s.hover == PanelElement::None; ++pass) {
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.active == (pass == 0) && r.onPanel && r.panelId == kToolbarId) s.hover = m_panel.hitTest(r.panelU, r.panelV);
        }
    }
    s.pressed = m_panelPressed;
    s.widgetsOpen = m_sheet == Sheet::Widgets;
    s.windowsOpen = m_sheet == Sheet::Windows;
    s.gamesOpen = m_sheet == Sheet::Games;
    s.settingsOpen = m_sheet == Sheet::Settings || m_sheet == Sheet::Picker;
    s.theaterOn = m_theater;
    s.passthroughOn = m_passthroughOn;
    s.keyboardOpen = m_keyboardOpen;
    s.updateBadge = updateBadge();

    switch (m_pendingRecord ? Recorder::State::Starting : m_recorder.state()) {
        case Recorder::State::Starting: s.record = RecordUiState::Starting; break;
        case Recorder::State::Recording:
            s.record = RecordUiState::Recording;
            s.recordSeconds = m_recorder.elapsedSeconds();
            break;
        case Recorder::State::Stopping: s.record = RecordUiState::Stopping; break;
        case Recorder::State::Idle: {
            bool failed = false;
            const uint64_t at = m_recorder.lastFinishedAt(&failed);
            if (at != 0 && GetTickCount64() - at < 4000) s.record = failed ? RecordUiState::Failed : RecordUiState::Saved;
            break;
        }
    }
    if (m_devQuietShot) {
        // A screenshot taken by dev command: draw the toolbar as if nothing were happening.
    } else if (m_pendingShot || m_screenshot.busy()) {
        s.shot = ShotUiState::Busy;
    } else {
        bool failed = false;
        const uint64_t at = m_screenshot.lastFinishedAt(&failed);
        if (at != 0 && GetTickCount64() - at < 3000) s.shot = failed ? ShotUiState::Failed : ShotUiState::Saved;
    }

    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t clock[8];
    if (clock12()) {
        swprintf(clock, 8, L"%d:%02d", t.wHour % 12 == 0 ? 12 : t.wHour % 12, t.wMinute);
        s.clockSuffix = t.wHour < 12 ? L"AM" : L"PM";
    } else {
        swprintf(clock, 8, L"%02d:%02d", t.wHour, t.wMinute);
    }
    s.clock = clock;
    const sys::ControllerBatteries b = m_batteries.latest();
    for (int h = 0; h < 2; ++h) s.battery[h] = b.found && b.hands[h].connected ? b.hands[h].percent : -1;
    return s;
}

GamesPanel::State Overlay::gamesState() const {
    GamesPanel::State s;
    s.gamesVersion = m_gameListVersion;
    s.loading = m_games.loading();
    s.scroll = m_gamesScroll;
    s.pressed = m_sheetHand >= 0 ? m_sheetPressed.index : GamesPanel::kNone;
    for (int pass = 0; pass < 2 && s.hover == GamesPanel::kNone; ++pass) {
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.active == (pass == 0) && r.onPanel && r.panelId == kSheetId) {
                s.hover = m_gamesPanel.hitTest(r.panelU, r.panelV, m_gamesScroll, m_gameList.size());
            }
        }
    }
    return s;
}

SettingsPanel::State Overlay::settingsState() const {
    SettingsPanel::State s;
    s.viveControllers = m_controllerKind[0] == ControllerKind::Vive || m_controllerKind[1] == ControllerKind::Vive;
    s.tab = m_settingsTab;
    s.tabScroll = m_tabScroll;
    s.tipsScroll = m_tipsScroll;
    s.notesScroll = m_notesScroll;
    s.handsFree = m_settings.handsFree;
    s.screensToView = m_settings.screensToView;
    s.swipeTyping = m_settings.swipeTyping;
    if (m_settingsTab == SettingsTab::Overlay) fillRepairState(s);
    if (m_settingsTab == SettingsTab::Recording) fillRecordingState(s);
    if (m_settingsTab == SettingsTab::Shortcuts) {
        std::wstring missing;
        for (size_t i = 0; i < kShortcutCount; ++i) {
            s.shortcuts.push_back(shortcutRow(shortcutLabel(static_cast<Shortcut>(i)), m_settings.shortcuts[i], missing));
        }
        if (m_devShortcutsDemo) {
            // For screenshots: what a set-up tab looks like, without touching the saved shortcuts.
            const wchar_t* demo[][2] = {{L"Ctrl+Alt+O", L"MOZA R5 Base: Button 12"}, {L"F12", L"MOZA R5 Base: Button 5"},
                                        {L"Ctrl+Alt+H", L""},
                                        {L"", L""},
                                        {L"", L""},
                                        {L"Ctrl+Alt+P", L""},
                                        {L"", L""},
                                        {L"Ctrl+Alt+S", L"Xbox: Back"},
                                        {L"", L""}};
            for (size_t i = 0; i < s.shortcuts.size() && i < std::size(demo); ++i) {
                for (int c = 0; c < 2; ++c) {
                    s.shortcuts[i].keys[c] = demo[i][c];
                    s.shortcuts[i].missing[c] = false;
                }
            }
            missing.clear();
        }
        s.captureRow = m_captureRow;
        s.captureColumn = m_captureColumn;
        s.shortcutNote = shortcutNoteText(missing, s.shortcutNoteWarn);
        if (s.shortcutNote.empty()) {
            s.shortcutNote = L"Shortcuts work over games too. The game still gets the key or button, so pick one it doesn't use. "
                             L"Plugins have theirs on their own pages.";
        }
    }
    s.pressed = m_sheetHand >= 0 ? m_sheetPressed : SettingsHit{};

    const auto l = effectiveLayout();
    s.theater = m_theater;
    s.size = sizeToSlider();
    const float radians = l.curved ? l.primaryWidthM / l.distanceM : 2.0f * std::atan(l.primaryWidthM / (2.0f * l.distanceM));
    wchar_t text[32];
    swprintf(text, 32, L"%d°", static_cast<int>(std::lround(radians * 180.0f / kPi)));
    s.sizeText = text;
    s.distance = distanceToSlider();
    swprintf(text, 32, L"%.1f m", l.distanceM);
    s.distanceText = text;
    s.curved = m_settings.layout.curved;
    s.environment = m_settings.environment;
    s.pictureOn = wantPicture();
    s.choosingPicture = m_background.choosing();
    s.pictureError = !s.choosingPicture && !m_background.message().empty();
    s.pictureNote = s.choosingPicture ? L"Reading and copying the picture…"
                    : s.pictureError  ? m_background.message()
                                      : L"Any photo works. A 360° panorama (twice as wide as high) surrounds you.";
    s.clock12 = clock12();

    // Pimax settings
    const QualityState q = m_quality.state();
    auto percent = [](float v) { return std::to_wstring(std::lround(v * 100)) + L"%"; };
    auto choice = [](const std::vector<pimax::Option>& options, int value, bool enabled) {
        SettingsPanel::Choice c;
        for (size_t i = 0; i < options.size(); ++i) {
            c.labels.push_back(options[i].label);
            if (options[i].value == value) c.selected = static_cast<int>(i);
        }
        c.enabled = enabled;
        return c;
    };
    s.pimaxLoaded = q.loaded;
    s.pimaxValid = q.valid;
    s.brightness = q.brightness / 100.0f;
    s.brightnessText = std::to_wstring(q.brightness);
    s.dimmingSupported = q.dimmingSupported;
    s.dimmingLocked = q.dimmingLocked;
    s.dimming = q.dimming;
    s.dimmingText = percent(q.dimming);
    s.dimmingNote = q.dimmingNote;
    const std::wstring profile = q.currentTitle();
    s.headsetNote = q.profilesAvailable
                        ? L"Brightness and local dimming are part of the Pimax EVO profile (" + profile + L", Quality tab)."
                        : L"These are Pimax's global settings.";

    s.qualityView = m_qualityView;
    s.profilesAvailable = q.profilesAvailable;
    s.profileTitle = profile;
    s.profileModified = q.modified;
    s.profileIsDefault = q.currentIsDefault();
    s.profileBusy = q.busy;
    s.profileMessage = q.message;
    s.profileMessageError = q.messageError;
    for (size_t i = 0; i < q.profiles.size(); ++i) {
        s.profileTitles.push_back(q.profiles[i].title);
        if (q.profiles[i].id == q.currentId) s.currentProfile = static_cast<int>(i);
        if (q.profiles[i].id == m_confirmProfileId) s.confirmProfile = static_cast<int>(i);
        if (q.profiles[i].id == m_deleteProfileId) s.deleteProfile = static_cast<int>(i);
        s.profileDeletable.push_back(!q.profiles[i].isDefault() && q.profiles[i].id != q.currentId);
    }
    s.profileScroll = m_profileScroll;
    if (m_qualityView == QualityView::NewProfile) {
        s.newName = m_newName;
        s.caret = GetTickCount64() % 1000 < 600;
        s.newNameNote = m_newNameNote;
        s.newNameError = m_newNameError;
        // Suggestions: game names that aren't profiles yet.
        for (const Game& game : m_gameList) {
            if (s.nameChips.size() >= 6) break;
            const bool taken = std::any_of(q.profiles.begin(), q.profiles.end(), [&](const ProfileInfo& p) {
                return _wcsicmp(p.title.c_str(), game.name.c_str()) == 0;
            });
            if (!taken && !game.name.empty()) s.nameChips.push_back(game.name);
        }
    }
    s.renderRate = (q.renderRate - kMinQuality) / (kMaxQuality - kMinQuality);
    s.renderText = q.renderLevel == -1 ? std::wstring(L"Auto") : percent(q.renderRate);
    s.quad = choice(pimax::quadViewsOptions(), q.quadLevel, q.quadSupported && !q.quadBlocked);
    s.quadNote = !q.quadSupported                     ? L"Not supported by this headset."
                 : q.quadBlocked                      ? L"Turn off FOV cropping in Pimax EVO to use Quad Views."
                 : q.quadLevel == pimax::kQuadViewsCustom ? L"Custom (set in Pimax EVO). Only for OpenXR games that support it."
                                                      : L"Only for OpenXR games that support Quad Views.";
    s.center = choice(pimax::centerRenderingOptions(), q.centerLevel, q.centerSupported);
    s.centerNote = q.centerSupported ? L"Renders the edges of the view at a lower resolution." : L"Not supported by this headset.";
    s.aswAvailable = q.aswAvailable;
    s.smartSmoothing = q.smartSmoothing;
    s.qualityNote = L"Games pick up changes when they start. A game can also have its own settings: the gear on its tile in Games.";

    // A game's settings
    const GameQuality g = m_quality.game();
    s.gameName = m_gameSettingsName;
    s.gameLoaded = g.loaded && g.gameId == m_gameSettingsId;
    s.gameRender = choice(pimax::renderPresetOptions(), g.renderLevel, true);
    s.gameCustomRate = g.renderLevel == pimax::kRenderCustom;
    s.gameRenderRate = (g.renderRate - kMinQuality) / (kMaxQuality - kMinQuality);
    s.gameRenderText = s.gameCustomRate      ? percent(g.renderRate)
                       : g.renderLevel == -1 ? std::wstring(L"Auto: the resolution Pimax recommends.")
                                             : L"Render scale " + percent(pimax::renderPresetRate(g.renderLevel)) + L".";
    s.gameQuad = choice(pimax::quadViewsOptions(), g.quadLevel, true);
    s.gameCenter = choice(pimax::centerRenderingOptions(), g.centerLevel, g.centerSupported);
    s.gameSmoothing = g.smartSmoothing;
    s.gameHalfRate = g.halfRate;
    s.gameAswAvailable = g.aswAvailable;
    s.gameNote = g.ownSettings ? L"Pimax applies these when it starts the game: from Pimax EVO, Pimax Play or Games here."
                               : L"No settings of its own yet: the game starts with the global ones, shown here. Change one to "
                                 L"give it its own.";

    s.volumeValid = m_headsetVolume.valid();
    s.volume = m_headsetVolume.level();
    s.volumeText = std::to_wstring(std::lround(m_headsetVolume.level() * 100)) + L"%";
    s.muted = m_headsetVolume.muted();
    s.volumeNote = m_headsetVolume.isDefaultFallback() ? L"Windows default output: " + m_headsetVolume.deviceName()
                                                       : m_headsetVolume.deviceName();

    const auto& d = m_audio.defaults();
    for (size_t i = 0; i < m_audio.outputs().size(); ++i) {
        s.outputs.push_back(m_audio.outputs()[i].name);
        if (m_audio.outputs()[i].id == d.output[0]) s.defaultOutput = static_cast<int>(i);
    }
    for (size_t i = 0; i < m_audio.inputs().size(); ++i) {
        s.inputs.push_back(m_audio.inputs()[i].name);
        if (m_audio.inputs()[i].id == d.input[0]) s.defaultInput = static_cast<int>(i);
    }
    s.canRestore = !m_settings.audioRestore.empty();
    if (s.canRestore) {
        auto name = [&](const std::wstring& id) {
            const std::wstring n = m_audio.nameOf(id);
            return n.empty() ? std::wstring(L"(disconnected)") : n;
        };
        s.restoreText = L"Output: " + name(m_settings.audioRestore.output[0]) + L"\nInput: " +
                        name(m_settings.audioRestore.input[0]);
    }

    // Updates
    const UpdateStatus us = m_updater.status();
    const std::wstring latest(us.latest.begin(), us.latest.end());
    const std::string version = PD_VERSION;
    s.version = std::wstring(version.begin(), version.end());
    s.updateAuto = m_settings.updateCheck;
    s.updateCanInstall = m_updater.canInstall() && us.hasExeAsset;
    s.updateNote = m_updater.canInstall() ? std::wstring() : m_updater.installNote();
    using UState = UpdateStatus::State;
    s.updateAvailable = us.state == UState::Available || us.state == UState::Downloading || us.state == UState::Installing;
    s.updateSkipped = s.updateAvailable && latest == m_settings.updateSkipped;
    s.updateBusy = us.state == UState::Checking || us.state == UState::Downloading || us.state == UState::Installing;
    switch (us.state) {
        case UState::Idle: s.updateLine = m_settings.updateCheck ? L"Checks for updates shortly after start" : L"Automatic checks are off"; break;
        case UState::Checking: s.updateLine = L"Checking GitHub for updates\u2026"; break;
        case UState::UpToDate: s.updateLine = L"Up to date \u00b7 checked at " + us.checkedAt; break;
        case UState::Available:
            s.updateTone = us.error.empty() ? 1 : 2;
            s.updateLine = !us.error.empty() ? L"Update failed: " + us.error
                           : s.updateSkipped ? L"Version " + latest + L" is available (skipped)"
                                             : L"Version " + latest + L" is available";
            if (m_updater.canInstall() && !us.hasExeAsset) {
                s.updateNote = L"This release can't be installed from the headset; get it from the download page.";
            }
            break;
        case UState::Downloading:
            s.updateTone = 1;
            s.updateLine = L"Downloading " + latest + L"\u2026 " + std::to_wstring(us.progress) + L"%";
            s.updateProgress = us.progress;
            break;
        case UState::Installing:
            s.updateTone = 1;
            s.updateLine = L"Installing " + latest + L"; the overlay restarts in a moment";
            s.updateProgress = 100;
            break;
        case UState::Error:
            s.updateTone = 2;
            s.updateLine = us.error;
            break;
    }
    if (s.updateAvailable && !us.notes.empty()) {
        s.notesTitle = L"What's new in " + latest;
        s.updateNotes = us.notes;
    }

    // Hover (computed last: hit testing needs the rest of the state, e.g. the tab and device counts).
    for (int pass = 0; pass < 2 && s.hover.control == SettingsControl::None; ++pass) {
        for (int h = 0; h < 2; ++h) {
            const HandRay& r = m_pointer.ray(h);
            if (r.active == (pass == 0) && r.onPanel && r.panelId == kSheetId) {
                s.hover = m_settingsPanel.hitTest(r.panelU, r.panelV, s);
            }
        }
    }
    return s;
}

KeyboardPanel::State Overlay::keyboardState() const {
    KeyboardPanel::State s;
    const size_t count = keyboardKeys().size();
    s.keys.assign(count, 0);
    for (size_t i = 0; i < count; ++i) {
        const int key = static_cast<int>(i);
        if (m_keys.isDown(key)) s.keys[i] |= KeyboardPanel::kDown;
        if (m_keys.isLatched(key)) s.keys[i] |= KeyboardPanel::kLatched;
    }
    s.choices = swipeChoices();
    if (m_offeredWord.empty()) {
        for (size_t i = 0; i < s.choices.size(); ++i) {
            if (s.choices[i] == m_swiped.typed) s.chosen = static_cast<int>(i);
        }
    }
    for (int h = 0; h < 2; ++h) {
        const HandRay& r = m_pointer.ray(h);
        if (!r.onPanel || r.panelId != kKeyboardId) continue;
        if (const int choice = KeyboardPanel::choiceAt(r.panelU, r.panelV, s.choices.size()); choice >= 0) {
            s.hoverChoice = choice;
            continue;
        }
        const int key = m_keyboardPanel.hitTest(r.panelU, r.panelV);
        if (key >= 0) s.keys[key] |= KeyboardPanel::kHover;
    }
    for (int h = 0; h < 2; ++h) {
        if (!m_swipe[h].active()) continue;
        s.keys[m_swipe[h].key()] |= KeyboardPanel::kDown;
        if (m_swipe[h].swiping()) s.trails[h] = m_swipe[h].path();
    }
    s.layout = m_keyboardLayout;
    s.shift = m_keys.shiftDown();
    s.caps = m_keys.capturing() ? m_captureCaps : m_capsOn;
    return s;
}

bool Overlay::updateBadge() const {
    const UpdateStatus us = m_updater.status();
    return us.state == UpdateStatus::State::Available &&
           std::wstring(us.latest.begin(), us.latest.end()) != m_settings.updateSkipped;
}

void Overlay::updateIdle(double now, bool mounted) {
    if (now >= m_nextIdleConfigRead) {
        m_nextIdleConfigRead = now + kIdleConfigReadSeconds;
        const int seconds = pvr_getIntConfig(m_session, "screen_off_timeout_second", kDefaultScreenOffSeconds);
        if (seconds != m_idle.timeout() || m_nextIdleSample == 0) {
            LOG("idle: screen off after %d s without headset motion%s", seconds, seconds <= 0 ? " (disabled)" : "");
            m_idle.setTimeout(seconds);
        }
    }
    if (now < m_nextIdleSample) return;
    m_nextIdleSample = now + kIdleSampleSeconds;

    // Sampled outside the frame pacing: while the screen is off the runtime may stop pacing frames,
    // and waking up must not depend on that.
    pvrTrackingState tracking{};
    pvrInputState input{};
    const bool haveTracking = pvr_getTrackingState(m_session, now, &tracking) == pvr_success;
    const bool haveInput = pvr_getInputState(m_session, &input) == pvr_success;
    for (int h = 0; h < 2; ++h) {
        ControllerAdapter once;  // a sample of its own: the frame loop's adapters keep their state
        adaptInput(once, m_controllerKind[h], h, input);
    }

    IdleSample s;
    s.now = now;
    s.mounted = mounted;
    s.userInput = m_devAwake;
    if (haveTracking) {
        const auto& head = tracking.HeadPose;
        s.orientationValid = (head.StatusFlags & pvrStatus_OrientationTracked) != 0;
        s.positionValid = (head.StatusFlags & pvrStatus_PositionTracked) != 0;
        s.orientation = fromPvr(head.ThePose).orientation;
        s.position = fromPvr(head.ThePose).position;
    }
    if (haveInput) {
        for (int h = 0; h < 2; ++h) {
            const float stick = std::hypot(input.JoyStick[h].x, input.JoyStick[h].y);
            if (input.HandButtons[h] != 0 || input.Trigger[h] > 0.5f || input.Grip[h] > 0.5f || stick > 0.5f) {
                s.userInput = true;
            }
        }
    }

    // The runtime's key is named backwards: display_blank = 0 turns the panels off, 1 turns them on.
    switch (m_idle.update(s)) {
        case IdleMonitor::Action::ScreenOff: {
            const pvrResult r = pvr_setIntConfig(m_session, "display_blank", 0);
            LOG("idle: no headset motion for %.0f s, screen off (display_blank=0 -> %d)", m_idle.timeout(), r);
            m_sessionStart = -1;  // taken off: the next session starts when it wakes
            break;
        }
        case IdleMonitor::Action::ScreenOn: {
            const pvrResult r = pvr_setIntConfig(m_session, "display_blank", 1);
            LOG("idle: %s, screen on (display_blank=1 -> %d)", m_idle.lastWakeReason(), r);
            m_sessionStart = now;
            break;
        }
        case IdleMonitor::Action::None: break;
    }
}

// Developer commands, for testing and for taking screenshots without wearing the headset. Write one
// command per line to %LOCALAPPDATA%\PVRBetterOverlay\command.request; the file is consumed when read.
//   record-test             silent 5 s recording        screenshot          right-eye PNG
//   sheet games|settings|none                           tab display|overlay|shortcuts|headset|quality|audio|updates|tips
//   shortcuts-demo on|off   hud-ring <inner> <outer>|off   hud-volume <0-100|mute|off>
//   quality-view main|profiles|new   profile-name <ascii>   game-settings <tile index>
//   theater on|off          show on|off                 passthrough         (toggle)
//   recenter [full]         awake on|off                (awake keeps the screen from turning off)
//   controllers on|off      (hide controller models and lasers)
//   keyboard on|off         update-check
//   layout <width_m> <distance_m>   (primary screen size and distance, saved like the sliders)
void Overlay::runDevCommands(double now, const pvrPosef& head) {
    const std::wstring dir = appDataDir();
    // Older single-purpose request files still work.
    for (const auto& [file, command] : {std::pair{L"\\record-test.request", "record-test"},
                                        std::pair{L"\\vst-test.request", "passthrough"}}) {
        const std::wstring path = dir + file;
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        DeleteFileW(path.c_str());
        runDevCommand(command, now, head);
    }

    const std::wstring path = dir + L"\\command.request";
    FILE* f = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
    if (!f) return;
    std::string text;
    char buf[512];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
    fclose(f);
    DeleteFileW(path.c_str());
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find_first_of("\r\n", start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        line.erase(0, line.find_first_not_of(" \t"));
        line.erase(line.find_last_not_of(" \t") + 1);
        if (!line.empty()) runDevCommand(line, now, head);
    }
}

void Overlay::runDevCommand(const std::string& line, double now, const pvrPosef& head) {
    LOG("dev command: %s", line.c_str());
    const size_t space = line.find(' ');
    const std::string cmd = line.substr(0, space);
    const std::string arg = space == std::string::npos ? "" : line.substr(space + 1);
    const bool on = arg == "on" || arg == "1";
    if (cmd == "record-test") {
        if (m_recorder.state() != Recorder::State::Idle || m_pendingRecord) return;
        RecorderOptions silent;
        silent.capture = captureSettings();
        silent.silent = true;
        requestRecording(silent);
        m_testRecordStopAt = now + 5.5;
    } else if (cmd == "screenshot") {
        m_devQuietShot = true;  // keep "Capturing..." off the toolbar in the picture
        requestScreenshot();
    } else if (cmd == "controllers") {
        m_devHideControllers = !on;
    } else if (cmd == "sheet") {
        if (arg == "picker") openPicker();
        else openSheet(arg == "games" ? Sheet::Games
                  : arg == "settings" ? Sheet::Settings
                  : arg == "widgets"  ? Sheet::Widgets
                  : arg == "windows"  ? Sheet::Windows
                                      : Sheet::None);
    } else if (cmd == "windows-tab") {
        activateWindows({arg == "open" ? WindowsControl::TabOpen : WindowsControl::TabAdded});
    } else if (cmd == "window-page") {
        openWindowPage(static_cast<size_t>(std::atoi(arg.c_str())));
    } else if (cmd == "window-add") {
        // window-add <part of the title>: the first open window whose title contains it
        m_windows.refreshOpenWindows();
        const std::wstring part(arg.begin(), arg.end());
        bool found = false;
        for (const auto& w : m_windows.openWindows()) {
            if (part.empty() || w.title.find(part) == std::wstring::npos) continue;
            LOG("dev: adding \"%ls\" -> %d", w.title.c_str(), m_windows.add(w.hwnd));
            found = true;
            break;
        }
        if (!found) LOG("dev command: no open window titled like \"%s\"", arg.c_str());
    } else if (cmd == "window-pin") {
        // window-pin <row> on|off
        const int row = std::atoi(arg.c_str());
        if (row >= 0 && static_cast<size_t>(row) < m_windows.count()) m_windows.setPinned(row, arg.find(" on") != std::string::npos);
    } else if (cmd == "plugin") {
        // plugin <id | racing | system> [widgets|look|presets|settings|about]: that plugin's page
        std::string id = arg.substr(0, arg.find(' '));
        const std::string tab = arg.find(' ') == std::string::npos ? "" : arg.substr(arg.find(' ') + 1);
        if (id == "racing") id = widgets::kBuiltinPluginId;
        if (id == "system") id = widgets::kSystemPluginId;
        openPluginPage(id, tab == "look"       ? WidgetsTab::Look
                           : tab == "presets"  ? WidgetsTab::Presets
                           : tab == "settings" ? WidgetsTab::Settings
                           : tab == "shortcuts" ? WidgetsTab::Shortcuts
                           : tab == "about"    ? WidgetsTab::About
                                               : WidgetsTab::Widgets);
    } else if (cmd == "plugins") {
        setWidgetsView(WidgetsView::Plugins);
    } else if (cmd == "widget-page") {
        const int row = std::atoi(arg.c_str());
        activateWidgets({WidgetsControl::WidgetOpen, row});
    } else if (cmd == "preset") {
        m_widgets.activatePreset(m_pluginPage, std::wstring(arg.begin(), arg.end()));
    } else if (cmd == "preset-new") {
        setWidgetsView(WidgetsView::NewPreset);
    } else if (cmd == "widget") {
        // widget <id or plugin/id> on|off
        const std::string id = arg.substr(0, arg.find(' '));
        const std::string state = arg.find(' ') == std::string::npos ? "" : arg.substr(arg.find(' ') + 1);
        int e = m_widgets.find(id);
        if (e < 0) e = m_widgets.find(std::string(widgets::kBuiltinPluginId) + "/" + id);
        if (e < 0) e = m_widgets.find(std::string(widgets::kSystemPluginId) + "/" + id);
        if (e >= 0) m_widgets.setEnabled(static_cast<size_t>(e), state == "on" || state == "1");
        else LOG("dev command: no widget %s", id.c_str());
    } else if (cmd == "widget-style") {
        // widget-style <standard|detailed|large|minimal> [transparent]: the open plugin's theme
        const std::string name = arg.substr(0, arg.find(' '));
        m_widgets.setStyle(m_pluginPage, name == "detailed" ? widgets::Style::Detailed
                                         : name == "large"  ? widgets::Style::Large
                                         : name == "minimal" ? widgets::Style::Minimal
                                                            : widgets::Style::Standard);
        m_widgets.setTransparent(m_pluginPage, arg.find("transparent") != std::string::npos);
    } else if (cmd == "tab") {
        setSettingsTab(arg == "headset"   ? SettingsTab::Headset
                       : arg == "quality" ? SettingsTab::Quality
                       : arg == "audio"   ? SettingsTab::Audio
                       : arg == "updates" ? SettingsTab::Updates
                       : arg == "tips"    ? SettingsTab::Tips
                       : arg == "overlay"   ? SettingsTab::Overlay
                       : arg == "shortcuts" ? SettingsTab::Shortcuts
                       : arg == "recording" ? SettingsTab::Recording
                                          : SettingsTab::Display);
    } else if (cmd == "shortcuts-demo") {
        m_devShortcutsDemo = on;
    } else if (cmd == "hud-ring") {
        // hud-ring <inner 0..1> <outer 0..1> | off: the hands-free rings, as if the buttons were held
        if (arg == "off" || arg.empty()) {
            m_devRingInner = -1;
        } else {
            m_devRingInner = std::clamp(static_cast<float>(std::atof(arg.c_str())), 0.0f, 1.0f);
            const size_t second = arg.find(' ');
            m_devRingOuter = second == std::string::npos ? 0.0f : std::clamp(static_cast<float>(std::atof(arg.c_str() + second)), 0.0f, 1.0f);
        }
    } else if (cmd == "hud-volume") {
        // hud-volume <0-100|mute> | off: the volume indicator, held on
        m_devVolume = arg == "off" || arg.empty() ? -1 : arg == "mute" ? 1000 : std::clamp(std::atoi(arg.c_str()), 0, 100);
    } else if (cmd == "quality-view") {
        setQualityView(arg == "profiles" ? QualityView::Profiles : arg == "new" ? QualityView::NewProfile : QualityView::Main);
    } else if (cmd == "profile-name") {
        m_newName = std::wstring(arg.begin(), arg.end());
    } else if (cmd == "game-settings") {
        openGameSettings(static_cast<size_t>(std::atoi(arg.c_str())));
    } else if (cmd == "volume") {
        refreshHeadsetVolume();
        if (arg == "mute" || arg == "unmute") {
            m_headsetVolume.setMuted(arg == "mute");
        } else if (!arg.empty()) {
            m_headsetVolume.setLevel(static_cast<float>(std::atof(arg.c_str())) / 100.0f);
        }
        LOG("dev: headset volume %.0f%%%s (%ls)", m_headsetVolume.level() * 100, m_headsetVolume.muted() ? " muted" : "",
            m_headsetVolume.deviceName().c_str());
    } else if (cmd == "theater") {
        setTheater(on);
    } else if (cmd == "show") {
        setVisible(on, "dev command");
    } else if (cmd == "passthrough") {
        togglePassthrough();
    } else if (cmd == "recenter") {
        recenter(head);
        // "recenter full" also takes the head's pitch and roll, so the screens face a headset lying
        // crooked on a desk squarely (for screenshots).
        if (arg == "full") m_anchor = m_screensAnchor = fromPvr(head);
    } else if (cmd == "layout") {
        float width = 0, distance = 0;
        if (sscanf_s(arg.c_str(), "%f %f", &width, &distance) == 2) {
            setDistance(distance, now);
            setPrimaryWidth(width, now);
        }
    } else if (cmd == "keyboard") {
        setKeyboardOpen(on);
    } else if (cmd == "update-check") {
        m_updater.checkNow();
    } else if (cmd == "awake") {
        m_devAwake = on;
    } else {
        LOG("dev command: unknown");
    }
}

void Overlay::logStatusChanges(const pvrHmdStatus& s) {
    if (std::memcmp(&s, &m_lastStatus, sizeof s) != 0) {
        LOG("hmd status: ready=%d present=%d mounted=%d visible=%d inputFocus=%d displayLost=%d quit=%d",
            s.ServiceReady, s.HmdPresent, s.HmdMounted, s.IsVisible, s.HasInputFocus, s.DisplayLost, s.ShouldQuit);
        m_lastStatus = s;
    }
}

// ---- Shortcuts ------------------------------------------------------------------------------------------

std::array<InputCode, 2>* Overlay::shortcutBinding(const std::string& plugin, int row) {
    if (row < 0) return nullptr;
    if (plugin.empty()) return row < static_cast<int>(kShortcutCount) ? &m_settings.shortcuts[row] : nullptr;
    const auto& defs = m_widgets.shortcutsOf(plugin);
    return row < static_cast<int>(defs.size()) ? &m_settings.pluginShortcuts[plugin + "/" + defs[row].id] : nullptr;
}

std::wstring Overlay::shortcutName(const std::string& plugin, int row) const {
    if (plugin.empty()) return shortcutLabel(static_cast<Shortcut>(row));
    return m_widgets.pluginTitle(plugin) + L": " + m_widgets.shortcutsOf(plugin)[row].name;
}

ShortcutRow Overlay::shortcutRow(const std::wstring& name, const std::array<InputCode, 2>& codes, std::wstring& missing) const {
    ShortcutRow row;
    row.name = name;
    for (int c = 0; c < 2; ++c) {
        row.keys[c] = describeInput(codes[c]);
        row.missing[c] = codes[c].kind == InputCode::Kind::Joystick && !m_inputs.connected(codes[c].instance);
        if (row.missing[c] && missing.empty()) missing = codes[c].deviceName;
    }
    return row;
}

std::wstring Overlay::shortcutNoteText(const std::wstring& missing, bool& warn) const {
    warn = false;
    if (m_captureRow >= 0) {
        return m_captureColumn == 0 ? L"Press the key (with Ctrl, Alt, Shift or Win if you like). Esc or a click on the field cancels."
                                    : L"Press a key, or a button on a wheel, button box or gamepad. Esc or a click on the field cancels.";
    }
    if (m_frameNow < m_shortcutNoteUntil) {
        warn = m_shortcutNoteWarn;
        return m_shortcutNote;
    }
    if (!missing.empty()) {
        warn = true;
        return missing + L" isn't plugged in: its shortcuts work again once it is.";
    }
    return {};
}

// One watcher reads the inputs for our shortcuts and the plugins' alike.
void Overlay::updateInputWanted() {
    bool keyboard = false, devices = false;
    const auto want = [&](const std::array<InputCode, 2>& codes) {
        for (const auto& code : codes) {
            if (code.kind == InputCode::Kind::Key) keyboard = true;
            if (code.kind == InputCode::Kind::Joystick || code.kind == InputCode::Kind::Gamepad) devices = true;
        }
    };
    for (const auto& codes : m_settings.shortcuts) want(codes);
    if (m_widgetsOk) {
        for (const auto& [key, codes] : m_settings.pluginShortcuts) {
            if (m_widgets.pluginEnabled(key.substr(0, key.find('/')))) want(codes);
        }
    }
    if (m_captureRow >= 0) {
        keyboard = true;
        if (m_captureColumn == 1) devices = true;
    }
    m_inputs.setWanted(keyboard, devices);
}

void Overlay::shortcutFieldClicked(const std::string& plugin, int row, int column, double now) {
    if (plugin == m_capturePlugin && row == m_captureRow && column == m_captureColumn) {
        stopShortcutCapture();
    } else {
        startShortcutCapture(plugin, row, column, now);
    }
}

void Overlay::clearShortcut(const std::string& plugin, int row, int column) {
    auto* binding = shortcutBinding(plugin, row);
    if (!binding || column < 0 || column > 1) return;
    LOG("shortcut: %ls cleared (%s)", shortcutName(plugin, row).c_str(), column == 0 ? "keyboard" : "alternative");
    (*binding)[column] = {};
    m_settings.save(m_settingsPath);
    updateInputWanted();
}

void Overlay::startShortcutCapture(const std::string& plugin, int row, int column, double now) {
    if (!shortcutBinding(plugin, row) || column < 0 || column > 1) return;
    m_capturePlugin = plugin;
    m_captureRow = row;
    m_captureColumn = column;
    m_captureUntil = now + 10.0;
    m_shortcutNoteUntil = 0;
    updateInputWanted();
    m_inputs.drain();  // only what's pressed from now on
    LOG("shortcut: waiting for %s for %ls", column == 0 ? "a key" : "a key or button", shortcutName(plugin, row).c_str());
}

void Overlay::stopShortcutCapture() {
    if (m_captureRow < 0) return;
    m_captureRow = m_captureColumn = -1;
    updateInputWanted();
}

bool Overlay::shortcutMatches(const InputCode& binding, const InputCode& pressed) const {
    if (binding.empty()) return false;
    if (binding.sameAs(pressed)) return true;
    // Windows sometimes gives a device a new instance (another USB port): the same model still counts, as long as
    // the device it was bound to isn't plugged in.
    return binding.kind == InputCode::Kind::Joystick && pressed.kind == InputCode::Kind::Joystick && binding.code == pressed.code &&
           IsEqualGUID(binding.product, pressed.product) && !m_inputs.connected(binding.instance);
}

void Overlay::updateShortcuts(const pvrPosef& head, double now) {
    const std::vector<InputCode> pressed = m_inputs.drain();
    if (m_captureRow >= 0 && now > m_captureUntil) {
        LOG("shortcut: nothing pressed, stopped waiting");
        stopShortcutCapture();
    }
    for (const InputCode& code : pressed) {
        if (m_captureRow >= 0) {
            if (code.kind == InputCode::Kind::Key && code.code == VK_ESCAPE && code.mods == 0) {
                stopShortcutCapture();
                continue;
            }
            if (m_captureColumn == 0 && code.kind != InputCode::Kind::Key) continue;  // the first column is the keyboard's
            // One input does one thing: take it from wherever it was.
            auto* binding = shortcutBinding(m_capturePlugin, m_captureRow);
            if (!binding) {
                stopShortcutCapture();
                continue;
            }
            std::wstring movedFrom;
            const auto take = [&](const std::string& plugin, int row) {
                auto* other = shortcutBinding(plugin, row);
                for (int c = 0; c < 2; ++c) {
                    if ((other == binding && c == m_captureColumn) || !(*other)[c].sameAs(code)) continue;
                    (*other)[c] = {};
                    if (other != binding) movedFrom = shortcutName(plugin, row);
                }
            };
            for (int i = 0; i < static_cast<int>(kShortcutCount); ++i) take({}, i);
            if (m_widgetsOk) {
                for (const std::string& id : m_widgets.pluginIds()) {
                    for (int i = 0; i < static_cast<int>(m_widgets.shortcutsOf(id).size()); ++i) take(id, i);
                }
            }
            (*binding)[m_captureColumn] = code;
            m_settings.save(m_settingsPath);
            LOG("shortcut: %ls = %ls", shortcutName(m_capturePlugin, m_captureRow).c_str(), describeInput(code).c_str());
            stopShortcutCapture();
            if (!movedFrom.empty()) {
                m_shortcutNote = describeInput(code) + L" was on " + movedFrom + L"; it does this now.";
                m_shortcutNoteWarn = true;
                m_shortcutNoteUntil = now + 6.0;
            }
            continue;
        }
        const auto pressedAny = [&](const std::array<InputCode, 2>& codes) {
            return shortcutMatches(codes[0], code) || shortcutMatches(codes[1], code);
        };
        bool done = false;
        for (size_t i = 0; i < kShortcutCount && !done; ++i) {
            if (!pressedAny(m_settings.shortcuts[i])) continue;
            runShortcut(static_cast<Shortcut>(i), head);
            done = true;
        }
        if (done || !m_widgetsOk) continue;
        for (const auto& [key, codes] : m_settings.pluginShortcuts) {
            const size_t slash = key.find('/');
            const std::string plugin = key.substr(0, slash);
            if (!pressedAny(codes) || !m_widgets.pluginEnabled(plugin)) continue;
            const auto& defs = m_widgets.shortcutsOf(plugin);
            for (size_t i = 0; i < defs.size(); ++i) {
                if (key.compare(slash + 1, std::string::npos, defs[i].id) == 0) runPluginShortcut(plugin, i, head);
            }
            break;
        }
    }
}

void Overlay::runPluginShortcut(const std::string& plugin, size_t index, const pvrPosef& head) {
    LOG("shortcut: %ls", shortcutName(plugin, static_cast<int>(index)).c_str());
    if (!widgets::isBuiltinPlugin(plugin)) {
        m_widgets.shortcutPressed(plugin, index);
    } else if (m_widgets.shortcutsOf(plugin)[index].id == widgets::kGameRecenterShortcut) {
        // Another game may use the button for something else.
        if (m_gameExe == L"le mans ultimate.exe") gameRecentered(head);
    }
}

void Overlay::runShortcut(Shortcut shortcut, const pvrPosef& head) {
    LOG("shortcut: %ls", shortcutLabel(shortcut));
    switch (shortcut) {
        case Shortcut::ToggleOverlay: setVisible(!m_visible, "shortcut"); break;
        case Shortcut::Recenter:
            // Like holding Home: the game and SteamVR too, and in a game the overlay stays hidden.
            recenterRuntime(head, m_frameNow);
            if (m_otherAppPid == 0) setVisible(true, "shortcut recenter");
            break;
        case Shortcut::HandsFree:
            m_settings.handsFree = !m_settings.handsFree;
            m_settings.save(m_settingsPath);
            LOG("hands-free mode %s", m_settings.handsFree ? "on" : "off");
            break;
        case Shortcut::Widgets:
            m_widgetsHidden = !m_widgetsHidden;
            LOG("widgets %s", m_widgetsHidden ? "hidden" : "shown again");
            break;
        case Shortcut::PinnedWindows:
            m_pinnedHidden = !m_pinnedHidden;
            LOG("pinned windows %s", m_pinnedHidden ? "hidden" : "shown again");
            break;
        case Shortcut::Passthrough: togglePassthrough(); break;
        case Shortcut::Theater: setTheater(!m_theater); break;
        case Shortcut::Screenshot:
            m_devQuietShot = false;
            requestScreenshot();
            break;
        case Shortcut::Record: toggleRecording(); break;
        case Shortcut::Count: break;
    }
}

// ---- Hands-free mode ----------------------------------------------------------------------------------------

namespace {
constexpr int kVolumeButtons = 2 | 4;              // "hmd_buttons": volume up, volume down
constexpr double kControllersIdleSeconds = 5.0;    // controllers untouched this long: the gaze points
constexpr double kHoldRingSeconds = 0.6;           // the rings stay this long once it holds down, then step aside
constexpr float kControllerTurnCos = 0.966f;       // a controller turned more than ~15 degrees is in use
constexpr float kControllerMoveM = 0.08f;
}  // namespace

void Overlay::watchControllerUse(const pvrInputState& input, const pvrTrackingState& tracking, double now) {
    for (int h = 0; h < 2; ++h) {
        const pvrPoseStatef& pose = tracking.HandPoses[h];
        if ((pose.StatusFlags & pvrStatus_OrientationTracked) == 0) {
            m_handRefValid[h] = false;
            continue;
        }
        bool used = input.HandButtons[h] != 0 || input.Trigger[h] > 0.3f || input.Grip[h] > 0.3f ||
                    std::hypot(input.JoyStick[h].x, input.JoyStick[h].y) > 0.3f;
        const Pose p = fromPvr(pose.ThePose);
        if (!m_handRefValid[h]) {
            m_handRef[h] = p.orientation;
            m_handRefPos[h] = p.position;
            m_handRefValid[h] = true;
        } else if (dot(rotate(p.orientation, {0, 0, -1}), rotate(m_handRef[h], {0, 0, -1})) < kControllerTurnCos ||
                   length(p.position - m_handRefPos[h]) > kControllerMoveM) {
            // Picked up (or put down): either way someone is handling it.
            used = true;
            m_handRef[h] = p.orientation;
            m_handRefPos[h] = p.position;
        }
        if (used) m_lastControllerUse = now;
    }
}

void Overlay::updateHandsFree(const pvrInputState& input, const pvrTrackingState& tracking, double now) {
    if (m_gazeTrigger == GazeTrigger::Click) m_gazeTrigger = GazeTrigger::Up;  // a click is one frame down
    watchControllerUse(input, tracking, now);
    if (!m_settings.handsFree) {
        m_handsFreeButton.cancel();
        m_gazeTrigger = GazeTrigger::Up;
        m_gazeActive = false;
        return;
    }

    const bool both = (m_hmdButtons & kVolumeButtons) == kVolumeButtons;
    const bool visible = m_visible && m_anchorValid;
    const bool wasPressed = m_handsFreeButton.pressed();
    const HandsFreeButton::Event e = m_handsFreeButton.update(both, visible, now);

    if (m_handsFreeButton.pressed() && !wasPressed) m_lastHandsFreeUse = now;  // the gaze points while they're held

    switch (e) {
        case HandsFreeButton::Event::Show:
            m_lastHandsFreeUse = now;
            setVisible(true, "hands-free");
            break;
        case HandsFreeButton::Event::Click:
            m_lastHandsFreeUse = now;
            m_gazeTrigger = GazeTrigger::Click;
            break;
        case HandsFreeButton::Event::Toggle:
            m_lastHandsFreeUse = now;
            setVisible(!m_visible, "hands-free");
            break;
        case HandsFreeButton::Event::HoldStart:
            m_lastHandsFreeUse = now;
            m_gazeTrigger = GazeTrigger::Held;
            m_holdSince = now;
            break;
        case HandsFreeButton::Event::HoldEnd:
            m_gazeTrigger = GazeTrigger::Up;
            break;
        case HandsFreeButton::Event::None: break;
    }

    const bool headTracked = (tracking.HeadPose.StatusFlags & pvrStatus_OrientationTracked) != 0;
    const bool wasActive = m_gazeActive;
    m_gazeActive = m_visible && m_anchorValid && headTracked &&
                   (m_lastHandsFreeUse > m_lastControllerUse || now - m_lastControllerUse > kControllersIdleSeconds);
    if (!m_gazeActive) m_gazeTrigger = GazeTrigger::Up;
    if (m_gazeActive != wasActive) LOG("hands-free: %s", m_gazeActive ? "the gaze points" : "the controllers point");
}

void Overlay::applyGaze(pvrTrackingState& tracking, pvrInputState& input) const {
    // The left hand drops out (a controller lying on the desk shouldn't point at things meanwhile); the right hand
    // is the head, its trigger the volume buttons.
    tracking.HandPoses[0].StatusFlags = 0;
    tracking.HandPoses[1] = tracking.HeadPose;
    pvrInputState gaze{};
    gaze.TimeInSeconds = input.TimeInSeconds;
    gaze.Trigger[1] = m_gazeTrigger == GazeTrigger::Up ? 0.0f : 1.0f;
    input = gaze;
}

void Overlay::updateVolume(double now) {
    // Follow the headset's audio device (it can change).
    if (now >= m_nextVolumeWatch) {
        m_nextVolumeWatch = now + 5.0;
        refreshHeadsetVolume();
    }
    // Changed elsewhere (Windows' volume flyout, keys, an app): show it too.
    const uint64_t changes = m_headsetVolume.externalChanges();
    if (changes == m_volumeChanges) return;
    m_volumeChanges = changes;
    refreshHeadsetVolume();
    m_volumeHud.percent = static_cast<int>(std::lround(m_headsetVolume.notifiedLevel() * 100));
    m_volumeHud.muted = m_headsetVolume.notifiedMuted();
    m_volumeHudUntil = now + kVolumeHudSeconds;
}

namespace {
constexpr double kVolumeComboWait = 0.15;   // hands-free: a press's step waits this long for the other button
constexpr double kVolumeRepeatDelay = 0.45;  // held: steps again after this long...
constexpr double kVolumeRepeatEvery = 0.12;  // ...and then this often
constexpr int kVolumeStepPercent = 5;
}  // namespace

void Overlay::updateHeadsetButtons(double now) {
    const int buttons = pvr_getIntConfig(m_session, "hmd_buttons", 0);
    const int previous = m_hmdButtons;
    if (buttons != previous) {
        LOG("headset buttons 0x%x", buttons);
        m_hmdButtons = buttons;
    }
    const int volume = buttons & kVolumeButtons;
    if (volume == 0) {
        // A tap shorter than the wait still steps.
        if (m_volumePending != 0 && !m_volumeCombo) stepHeadsetVolume(m_volumePending, now);
        m_volumePending = 0;
        m_volumeCombo = false;
        m_volumeBeforeButtons = -1;
        return;
    }
    // A headset with its own volume turns it itself; the Windows device's is turned here, as Pimax's overlay does.
    if (m_volumeInHeadset || !m_headsetVolume.valid()) return;
    if (m_volumeBeforeButtons < 0) m_volumeBeforeButtons = m_headsetVolume.level();
    if (volume == kVolumeButtons) {
        m_volumePending = 0;
        m_volumeRepeatAt = now + kVolumeRepeatDelay;
        if (m_settings.handsFree && !m_volumeCombo) {
            // Both together are hands-free's button, not the volume: put back what the first one changed.
            m_volumeCombo = true;
            if (std::fabs(m_headsetVolume.level() - m_volumeBeforeButtons) > 0.001f) m_headsetVolume.setLevel(m_volumeBeforeButtons);
            m_volumeHudUntil = 0;
        }
        return;
    }
    if (m_volumeCombo) return;  // until both are let go
    const int direction = (volume & 2) ? 1 : -1;
    const int pressed = volume & ~previous;
    if (pressed != 0) {
        m_volumePending = direction;
        m_volumePendingAt = now + (m_settings.handsFree ? kVolumeComboWait : 0.0);
        m_volumeRepeatAt = now + kVolumeRepeatDelay;
    }
    if (m_volumePending != 0 && now >= m_volumePendingAt) {
        stepHeadsetVolume(m_volumePending, now);
        m_volumePending = 0;
    } else if (m_volumePending == 0 && pressed == 0 && now >= m_volumeRepeatAt) {
        stepHeadsetVolume(direction, now);
        m_volumeRepeatAt = now + kVolumeRepeatEvery;
    }
}

void Overlay::stepHeadsetVolume(int direction, double now) {
    if (!m_headsetVolume.valid()) return;
    // To the next multiple of the step, like Windows' volume keys.
    const int percent = static_cast<int>(std::lround(m_headsetVolume.level() * 100));
    int next = direction > 0 ? (percent / kVolumeStepPercent + 1) * kVolumeStepPercent
                             : ((percent + kVolumeStepPercent - 1) / kVolumeStepPercent - 1) * kVolumeStepPercent;
    next = std::clamp(next, 0, 100);
    const bool unmute = direction > 0 && m_headsetVolume.muted();
    if (next != percent) m_headsetVolume.setLevel(next / 100.0f);
    if (unmute) m_headsetVolume.setMuted(false);
    LOG("headset volume %d%% (volume button)", next);
    m_volumeHud.percent = next;
    m_volumeHud.muted = m_headsetVolume.muted();
    m_volumeHudUntil = now + kVolumeHudSeconds;
}

void Overlay::pushHud(std::vector<const pvrLayerHeader*>& layerPtrs, const pvrPosef& head, double now) {
    m_hudGroup.layers.clear();
    if (!m_hudOk) return;
    const Pose headPose = fromPvr(head);
    auto add = [&](pvrTextureSwapChain chain, ID3D11ShaderResourceView* srv, int w, int h, Vec3 position, float widthM) {
        QuadLayer q;
        q.chain = chain;
        q.srv = srv;
        q.width = w;
        q.height = h;
        q.pose.position = position;
        q.worldPose = compose(headPose, q.pose);
        q.widthM = widthM;
        q.heightM = widthM * h / w;
        q.headLocked = true;
        m_hudGroup.layers.push_back(q);
    };
    // Hands-free's rings, in the middle of the view (they step aside soon after it holds down, out of the way of
    // what's being dragged).
    const auto stage = m_handsFreeButton.stage();
    const bool holding = stage == HandsFreeButton::Stage::Holding;
    if (m_devRingInner >= 0) {
        HudPanel::Ring ring;
        ring.inner = m_devRingInner;
        ring.outer = m_devRingOuter;
        ring.toggleArmed = m_devRingInner >= 1.0f;
        ring.holding = m_devRingOuter >= 1.0f;
        ring.overlayShown = m_visible;
        if (m_hud.updateRing(ring)) add(m_hud.ringChain(), m_hud.ringSrv(), HudPanel::kRingSize, HudPanel::kRingSize, {0, 0, -1.0f}, 0.11f);
    } else if (m_settings.handsFree && m_handsFreeButton.showRings(now) && (!holding || now - m_holdSince < kHoldRingSeconds)) {
        HudPanel::Ring ring;
        ring.inner = m_handsFreeButton.innerProgress(now);
        ring.outer = m_handsFreeButton.outerProgress(now);
        ring.toggleArmed = stage == HandsFreeButton::Stage::ToggleArmed || holding;
        ring.holding = holding;
        ring.overlayShown = m_visible;
        if (m_hud.updateRing(ring)) add(m_hud.ringChain(), m_hud.ringSrv(), HudPanel::kRingSize, HudPanel::kRingSize, {0, 0, -1.0f}, 0.11f);
    }
    // The volume, low in the view.
    if (m_devVolume >= 0) {
        m_volumeHud = m_devVolume > 100 ? HudPanel::Volume{m_volumeHud.percent, true} : HudPanel::Volume{m_devVolume, false};
        m_volumeHudUntil = now + 1.0;
    }
    if (now < m_volumeHudUntil && m_hud.updateVolume(m_volumeHud)) {
        add(m_hud.volumeChain(), m_hud.volumeSrv(), HudPanel::kVolumeWidth, HudPanel::kVolumeHeight, {0, -0.24f, -1.1f}, 0.30f);
    }
    pushLayerGroup(m_hudGroup, "indicators", layerPtrs, 0, head, now);
}

void Overlay::logButtonChanges(const pvrInputState& input) {
    // Spike diagnostics: tells us which buttons the runtime actually delivers to the overlay.
    if (input.HandButtons[0] != m_lastButtons[0] || input.HandButtons[1] != m_lastButtons[1]) {
        LOG("buttons L=0x%04x R=0x%04x", input.HandButtons[0], input.HandButtons[1]);
        m_lastButtons[0] = input.HandButtons[0];
        m_lastButtons[1] = input.HandButtons[1];
    }
}

void Overlay::readInput(pvrInputState& input) {
    pvr_getInputState(m_session, &input);
    logButtonChanges(input);  // as the runtime delivers them
    for (int h = 0; h < 2; ++h) {
        const ControllerKind kind = m_controllerKind[h];
        const bool trigger = input.Trigger[h] > 0.75f;
        const bool log = trigger && !m_rawTriggerDown[h] && kind != ControllerKind::Crystal;
        m_rawTriggerDown[h] = trigger;
        const float grip = input.Grip[h];
        adaptInput(m_controllerAdapter[h], kind, h, input);
        if (log) {
            LOG("controller %d (%s) trigger: raw grip %.2f force %.2f -> grip %.2f", h, controllerKindName(kind), grip,
                input.GripForce[h], input.Grip[h]);
        }
    }
}

void Overlay::setControllerKind(int hand, ControllerKind kind) {
    if (kind == m_controllerKind[hand]) return;
    const auto crystalModel = [](ControllerKind k) { return k == ControllerKind::Unknown || k == ControllerKind::Crystal; };
    const bool sameModel = crystalModel(kind) && crystalModel(m_controllerKind[hand]) && m_controllers[hand].mesh.valid();
    m_controllerKind[hand] = kind;
    m_pointer.setController(hand, kind);
    if (sameModel) return;
    m_controllers[hand] = loadControllerModel(m_device.get(), m_context.get(), kind, hand);
}

// Whether this is a Lighthouse setup, asked once at startup (a few times if the headset isn't ready to say yet).
void Overlay::checkTrackingStyle(double now) {
    constexpr double kRetrySeconds = 2;
    constexpr int kMaxAsks = 5;
    if (m_trackingStyleKnown || m_trackingStyleAsks >= kMaxAsks || now < m_nextTrackingStyleAsk) return;
    ++m_trackingStyleAsks;
    m_nextTrackingStyleAsk = now + kRetrySeconds;
    const int style = pvr_getTrackedDeviceIntProperty(m_session, pvrTrackedDevice_HMD,
                                                      pvrTrackedDeviceProp_Prop_HmdTrackingStyle_Int, -1);
    m_trackingStyleKnown = style > pvrHmdTrackingStyle_Unknown;
    m_lighthouse = usesLighthouse(controllerKindFromSetting(winrt::to_string(m_settings.controllerType)), style);
    LOG("tracking: %s (style %d, enable_lighthouse_tracking %d, controller_type %ls)", m_lighthouse ? "Lighthouse" : "inside-out",
        style, pvr_getIntConfig(m_session, "enable_lighthouse_tracking", -1), m_settings.controllerType.c_str());
}

// Lighthouse only: asks the runtime what a hand holds when it starts being tracked: never every frame, since some controller
// queries stall tracking (see system/pimaxplay.h). An unknown answer keeps the behavior for Crystal controllers.
void Overlay::updateControllerKinds(const pvrTrackingState& tracking, double now) {
    constexpr double kGoneSeconds = 5;   // untracked this long: another controller may come back
    constexpr double kRetrySeconds = 2;  // the type can be empty for a moment after connecting
    constexpr int kMaxAsks = 5;
    if (!m_lighthouse) return;
    if (controllerKindFromSetting(winrt::to_string(m_settings.controllerType)) != ControllerKind::Unknown) return;
    for (int h = 0; h < 2; ++h) {
        if ((tracking.HandPoses[h].StatusFlags & pvrStatus_OrientationTracked) == 0) continue;
        if (m_controllerSeenAt[h] >= 0 && now - m_controllerSeenAt[h] > kGoneSeconds) {
            m_controllerAsked[h] = false;
            m_controllerAsks[h] = 0;
        }
        m_controllerSeenAt[h] = now;
        if (m_controllerAsked[h] || now < m_nextControllerAsk[h]) continue;

        char type[128] = {};
        const double start = pvr_getTimeSeconds(m_env);
        pvr_getTrackedDeviceStringProperty(m_session, h == 0 ? pvrTrackedDevice_LeftController : pvrTrackedDevice_RightController,
                                           pvrTrackedDeviceProp_ControllerType_String, type, sizeof type);
        type[sizeof type - 1] = 0;
        m_nextControllerAsk[h] = now + kRetrySeconds;
        m_controllerAsked[h] = type[0] != 0 || ++m_controllerAsks[h] >= kMaxAsks;
        const ControllerKind kind = controllerKindFromType(type);
        LOG("controller %d: type '%s' -> %s (%.1f ms)", h, type, controllerKindName(kind),
            (pvr_getTimeSeconds(m_env) - start) * 1000);
        if (type[0] != 0) setControllerKind(h, kind);
    }
}

int Overlay::run() {
    long long frameIndex = 0;
    double lastTime = pvr_getTimeSeconds(m_env);
    double nextTopologyCheck = lastTime + kTopologyCheckSeconds;
    int waitErrors = 0, endErrors = 0;
    pvrLayerQuad panelQuad{};
    pvrLayerQuad gamesQuad{};
    pvrLayerQuad keyboardQuad{};
    pvrLayerQuad noticeQuad{};
    const double runStart = pvr_getTimeSeconds(m_env);
    pvrLayerEyeFov contentLayer{};
    std::vector<TexturedQuad> contentQuads;
    std::vector<MeshDraw> meshes;

    std::vector<pvrLayerQuad> quads;
    std::vector<const pvrLayerHeader*> layerPtrs;
    std::vector<ScreenTarget> targets;
    std::vector<Ribbon> ribbons;
    std::vector<Dot> dots;
    pvrLayerEyeFov pointerLayer{};
    pvrLayerEyeFov envLayer{};
    bool envShown = false;

    LOG("entering frame loop");
    for (;;) {
        pvrHmdStatus status{};
        if (pvr_getHmdStatus(m_session, &status) == pvr_success) {
            logStatusChanges(status);
            if (status.ShouldQuit) {
                LOG("runtime asked us to quit");
                return 0;
            }
            // Putting the headset on: the runtime resets the overlay to hidden, and the pose we centered
            // on while the headset lay on the desk is meaningless. Re-show and recenter on the real head.
            if (status.HmdMounted && !m_wasMounted) {
                m_needsMountRecenter = true;
                if (wantComposited()) publishVisibility(true);
            }
            m_wasMounted = status.HmdMounted != 0;
        }

        const double now = pvr_getTimeSeconds(m_env);
        m_frameNow = now;
        const float dt = static_cast<float>(std::clamp(now - lastTime, 0.0, 0.1));
        lastTime = now;
        updateIdle(now, m_wasMounted);

        m_updater.tick(now, m_settings.updateCheck);
        if (m_updater.restartRequested()) {
            // pi_server restarts its overlay app whenever it exits, which starts the new version.
            LOG("update installed; exiting so pi_server starts the new version");
            return 0;
        }
        if (!m_updateConfirmed && now - runStart > kUpdateConfirmSeconds) {
            m_updateConfirmed = true;
            m_updater.confirmStartup();
        }

        if (now >= nextTopologyCheck) {
            nextTopologyCheck = now + kTopologyCheckSeconds;
            auto monitors = enumerateMonitors();
            if (monitorsChanged(monitors)) {
                LOG("monitor layout changed");
                rebuildScreens(std::move(monitors));
            }
        }

        const pvrResult waitResult = pvr_waitToBeginFrame(m_session, frameIndex);
        if (waitResult != pvr_success) {
            // Pimax's overlay also skips frames here; the runtime throttles overlays at times.
            if (shouldLog(waitErrors)) LOG("pvr_waitToBeginFrame -> %d (frame %lld)", waitResult, frameIndex);
            ++frameIndex;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        pvr_beginFrame(m_session, frameIndex);

        const double displayTime = pvr_getPredictedDisplayTime(m_session, frameIndex);
        pvrTrackingState tracking{};
        pvr_getTrackingState(m_session, displayTime, &tracking);
        pvrInputState input{};
        m_headPositionTracked = (tracking.HeadPose.StatusFlags & pvrStatus_PositionTracked) != 0;
        checkTrackingStyle(now);
        updateControllerKinds(tracking, now);
        readInput(input);
        handleSystemButton(input, tracking, now);
        if (tracking.HeadPose.StatusFlags & pvrStatus_OrientationTracked) {
            m_lastHead = fromPvr(tracking.HeadPose.ThePose);
            m_lastHeadValid = true;
        }
        updateShortcuts(tracking.HeadPose.ThePose, now);
        updateVolume(now);
        updateHeadsetButtons(now);
        updateHandsFree(input, tracking, now);
        watchVisibleApp(now);
        updateGameExe();
        if ((wantComposited() ? 1 : 0) != m_publishedComposited) publishVisibility(false);
        if ((!m_anchorValid || m_needsMountRecenter) && (tracking.HeadPose.StatusFlags & pvrStatus_OrientationTracked)) {
            recenter(tracking.HeadPose.ThePose);
            m_needsMountRecenter = false;
        } else if (m_lighthouse && m_anchorValid && !m_anchorHadPosition && m_headPositionTracked) {
            // Centered before the position was known: base stations take a moment to find the headset, and the
            // head then jumps to its real place in the room. Follow it once.
            LOG("head position tracked now");
            recenter(tracking.HeadPose.ThePose);
        }
        if (m_reanchorUntil > 0 && (tracking.HeadPose.StatusFlags & pvrStatus_OrientationTracked)) {
            const Pose h = fromPvr(tracking.HeadPose.ThePose);
            m_anchor.orientation = quatFromYaw(yawOf(h.orientation));
            m_anchor.position = h.position;
            m_screensAnchor = m_anchor;
            if (now >= m_reanchorUntil) {
                m_reanchorUntil = 0;
                recenter(tracking.HeadPose.ThePose);  // the final spot, logged
            }
        }

        for (auto& s : m_screens) s.capture->poll();

        quads.clear();
        layerPtrs.clear();
        targets.clear();
        // Passthrough at the very bottom: a texture-less VST layer the runtime fills with the camera view.
        static const pvrLayerVST kPassthroughLayer{{pvrLayerType_VST, 0}};
        if (wantPassthroughLayer()) layerPtrs.push_back(&kPassthroughLayer.Header);

        if (std::wstring picture; m_background.poll(m_device.get(), m_context.get(), picture)) {
            // Only ever a copy of ours (background.<ext>), and not the one just written.
            if (_wcsicmp(picture.c_str(), m_settings.background.c_str()) != 0 &&
                _wcsnicmp(m_settings.background.c_str(), L"background.", 11) == 0 &&
                m_settings.background.find_first_of(L"\\/") == std::wstring::npos) {
                DeleteFileW((appDataDir() + L"\\" + m_settings.background).c_str());
            }
            m_settings.background = picture;
            showPicture(true);
            m_settingsDirtyAt = now;
        }

        // Environment next (behind everything else): whenever no game is in front, even with the screens hidden.
        const bool wantEnv = m_anchorValid && wantEnvironment();
        if (wantEnv != envShown) {
            LOG("environment %s", wantEnv ? "on" : "off");
            envShown = wantEnv;
        }
        if (wantEnv) {
            // Theater dims the scenery so the screen stands out.
            EnvironmentParams env{m_anchor, static_cast<float>(std::fmod(now, 3600.0)), m_theater ? 0.35f : 1.0f};
            if (wantPicture() && m_background.srv()) {
                env.picture = m_background.srv();
                env.pictureWidth = m_background.width();
                env.pictureHeight = m_background.height();
                if (!m_pictureLayerTried) {
                    m_pictureLayerTried = true;
                    m_pictureLayerOk = m_pictureLayer.initialize(m_env, m_session, m_device.get(), m_context.get(),
                                                                 kPictureLayerDensity, "picture");
                }
            }
            EyeLayer& envSource = env.picture && m_pictureLayerOk ? m_pictureLayer : m_envLayer;
            if (envSource.renderEnvironment(tracking.HeadPose.ThePose, now, env, envLayer)) {
                layerPtrs.push_back(&envLayer.Header);
            }
        }

        if (now >= m_nextDevCheck) {
            m_nextDevCheck = now + 0.5;
            runDevCommands(now, tracking.HeadPose.ThePose);
        }
        pollPassthrough(now);

        if (m_testRecordStopAt > 0 && now >= m_testRecordStopAt) {
            m_testRecordStopAt = 0;
            m_recorder.stop();
        }

        // While recording or taking a screenshot (or about to), draw everything into our own eye buffers:
        // Pimax's undistorted mirror (which both capture from) misplaces quad layers. See the capture rule in
        // overlay.h. The same while Pimax Play records, keeps an instant replay or takes a screenshot: it runs
        // PimaxToolkit on that mirror too.
        const bool captureActive = m_recorder.state() != Recorder::State::Idle || m_screenshot.busy() || m_pendingShot ||
                                   m_pendingRecord.has_value() || m_captureWatch.active();
        const bool recordMode = captureActive && ensureContentLayer();
        if (recordMode != m_recordMode) {
            LOG("record mode %s", recordMode ? "on (screens drawn in eye buffer)" : "off (quad layers)");
            m_recordMode = recordMode;
            for (auto& s : m_screens) s.mipDirty = true;
        }
        m_recordModeFrames = recordMode ? m_recordModeFrames + 1 : 0;
        startPendingCapture(now);

        // Sheet open/close animation runs even while hidden, so it's settled when the screens come back.
        const float animStep = dt / 0.22f;  // ~0.2 s
        m_sheetAnim = std::clamp(m_sheetAnim + (m_sheet != Sheet::None ? animStep : -animStep), 0.0f, 1.0f);
        if (m_sheetAnim == 0 && m_sheet == Sheet::None) m_sheetShown = Sheet::None;
        m_keyboardAnim = std::clamp(m_keyboardAnim + (m_keyboardOpen ? animStep : -animStep), 0.0f, 1.0f);
        if (m_keyboardOpen && now >= m_nextKeyboardLayoutCheck) {
            // Key labels follow the input language of the window that receives the keys.
            m_nextKeyboardLayoutCheck = now + 0.5;
            const DWORD thread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
            m_keyboardLayout = reinterpret_cast<uintptr_t>(GetKeyboardLayout(thread));
            m_capsOn = (GetKeyState(VK_CAPITAL) & 1) != 0;
            if (m_settings.swipeTyping) m_swipeTyper.setLayout(m_keyboardLayout);
        }

        // Widgets: fades, data, redraws. Their layers go in below, between the screens and the panels.
        const bool arrangingNow = arranging();
        const Pose headPose = fromPvr(tracking.HeadPose.ThePose);
        if (m_widgetsOk) {
            widgets::WidgetHost::Frame wf;
            wf.now = now;
            wf.dt = dt;
            wf.head = headPose;
            wf.headValid = (tracking.HeadPose.StatusFlags & pvrStatus_OrientationTracked) != 0;
            wf.overlayVisible = m_visible && m_anchorValid;
            wf.arranging = arrangingNow;
            if (m_widgetsView != WidgetsView::Plugins && m_widgetsView != WidgetsView::Import) wf.arrangePlugin = m_pluginPage;
            wf.gameExe = m_gameExe;
            wf.anchor = m_anchor;
            wf.anchorValid = m_anchorValid;
            wf.gameAnchor = m_otherAppPid != 0 ? m_gamePoses[m_otherAppPid] : m_anchor;
            updateSystem(now);
            m_system.update();  // takes in the hardware thread's latest and marks a change for the widgets
            wf.system = &m_system.snapshot();
            m_widgets.update(wf);
        }

        // Screens taking part (theater: primary only), laid out like Windows arranges them.
        std::vector<size_t> shown;
        std::vector<MonitorRect> rects;
        for (size_t i = 0; i < m_screens.size(); ++i) {
            if (!screenShown(i)) continue;
            shown.push_back(i);
            rects.push_back(m_screens[i].info.rect);
        }
        const auto placements = computeLayout(rects, effectiveLayout());

        // Windows shown in VR: captures, placement, images. Their layers go in right after the screens.
        updateWindows(now, dt, headPose, (tracking.HeadPose.StatusFlags & pvrStatus_OrientationTracked) != 0, placements,
                      shown, arrangingNow);

        if (m_visible && m_anchorValid) {
            copyFreshFrames();

            quads.reserve(shown.size());
            for (size_t k = 0; k < shown.size() && !arrangingNow; ++k) {  // screens step aside while arranging widgets
                const Screen& s = m_screens[shown[k]];
                const Pose world = compose(m_screensAnchor, placements[k].pose);
                targets.push_back({world, placements[k].widthM, placements[k].heightM, s.info.rect});
                if (!s.hasImage) continue;

                pvrLayerQuad q{};
                q.Header.Type = pvrLayerType_Quad;
                q.Header.Flags = 0;
                q.ColorTexture = s.chain;
                q.Viewport = {0, 0, s.width, s.height};
                q.QuadPoseCenter = toPvr(world);
                q.QuadSize = {placements[k].widthM, placements[k].heightM};
                quads.push_back(q);
            }
            if (!recordMode) {
                for (const auto& q : quads) layerPtrs.push_back(&q.Header);
            }
            // Windows in VR take the mouse like the screens (after them: indices up to `monitors` are monitors).
            const size_t monitors = targets.size();
            if (m_windowsOk) m_windows.screenTargets(targets);

            // UI: the toolbar below the screens, and the sheet (Games / Settings) that slides up above it.
            if (m_sheetShown == Sheet::Games) {
                uint64_t gamesVersion = 0;
                auto list = m_games.games(&gamesVersion);
                if (gamesVersion != m_gameListVersion) {
                    m_gameList = std::move(list);
                    m_gameListVersion = gamesVersion;
                }
            }
            const PanelTarget toolbar = placePanel(computePanelTarget(placements, shown), dt);
            const PanelTarget sheet = computeSheetTarget(toolbar);
            const PanelTarget keyboard = computeKeyboardTarget(toolbar);
            std::vector<PanelTarget> uiTargets{toolbar, sheet, keyboard};
            if (arrangingNow) m_widgets.targets(uiTargets);
            if (m_windowsOk && !arrangingNow) m_windows.panelTargets(uiTargets);
            // A hand holding a window doesn't move the cursor, click or scroll meanwhile.
            for (int h = 0; h < 2; ++h) m_pointer.setBusy(h, m_windowsOk && m_windows.grabbing(h));
            // Hands-free: the gaze stands in for the controllers (the head as the right hand, the volume buttons
            // as its trigger), so everything below works with it as it does with a controller.
            pvrTrackingState uiTracking = tracking;
            pvrInputState uiInput = input;
            if (m_gazeActive) applyGaze(uiTracking, uiInput);
            m_pointer.setGazeHand(m_gazeActive ? 1 : -1);
            const auto adjust =
                m_pointer.update(uiTracking, uiInput, targets, uiTargets, dt, [this](int hand) { pulse(hand); });
            if (arrangingNow) {
                const HandRay rays[2] = {m_pointer.ray(0), m_pointer.ray(1)};
                m_widgets.handleArranging(rays, uiInput, headPose, dt, [this](int hand) { pulse(hand); });
            } else {
                if (m_windowsOk) {
                    const HandRay rays[2] = {m_pointer.ray(0), m_pointer.ray(1)};
                    const std::vector<ScreenTarget> monitorTargets(targets.begin(), targets.begin() + monitors);
                    const auto action = m_windows.handleInput(rays, uiInput, monitorTargets, [this](int hand) { pulse(hand); });
                    if (action.kind == WindowHost::Action::Kind::OpenPage) openWindowPage(action.window);
                }
                applyLayoutAdjust(adjust, dt, now);
            }
            if (m_sheetShown == Sheet::Picker) updatePicker();
            updateUi(sheet, uiInput, tracking.HeadPose.ThePose, dt, now);
            updateKeyboardInput(keyboard, uiInput, now);
            const PanelTarget notice = computeNoticeTarget(toolbar);  // after input: it may have just been raised

            auto pushQuad = [&](pvrLayerQuad& quad, pvrTextureSwapChain chain, int w, int h, const PanelTarget& t) {
                quad = {};
                quad.Header.Type = pvrLayerType_Quad;
                quad.ColorTexture = chain;
                quad.Viewport = {0, 0, w, h};
                quad.QuadPoseCenter = toPvr(t.pose);
                quad.QuadSize = {t.widthM, t.heightM};
                layerPtrs.push_back(&quad.Header);
            };
            const bool toolbarReady = toolbar.enabled && m_panel.update(panelState());
            const bool keyboardReady = keyboard.enabled && m_keyboardPanel.update(keyboardState());
            const bool noticeReady = notice.enabled && m_notice.update(m_noticeState);
            bool sheetReady = false;
            pvrTextureSwapChain sheetChain = nullptr;
            ID3D11ShaderResourceView* sheetSrv = nullptr;
            if (sheet.enabled && m_sheetShown == Sheet::Games) {
                sheetReady = m_gamesPanel.update(gamesState(), m_gameList);
                sheetChain = m_gamesPanel.chain();
                sheetSrv = m_gamesPanel.srv();
            } else if (sheet.enabled && m_sheetShown == Sheet::Settings) {
                sheetReady = m_settingsPanel.update(settingsState());
                sheetChain = m_settingsPanel.chain();
                sheetSrv = m_settingsPanel.srv();
            } else if (sheet.enabled && m_sheetShown == Sheet::Widgets) {
                sheetReady = m_widgetsPanel.update(widgetsState());
                sheetChain = m_widgetsPanel.chain();
                sheetSrv = m_widgetsPanel.srv();
            } else if (sheet.enabled && m_sheetShown == Sheet::Windows) {
                sheetReady = m_windowsPanel.update(windowsState());
                sheetChain = m_windowsPanel.chain();
                sheetSrv = m_windowsPanel.srv();
            } else if (sheet.enabled && m_sheetShown == Sheet::Picker) {
                sheetReady = m_pickerPanel.update(pickerState(), m_browser.listing(), m_browser.places());
                sheetChain = m_pickerPanel.chain();
                sheetSrv = m_pickerPanel.srv();
            }
            m_windowGroup.layers.clear();
            if (m_windowsOk) m_windows.layers(m_windowGroup.layers);
            if (!recordMode) {
                // + toolbar, sheet, notice, keyboard, lasers, and the two indicators. Windows and widgets don't
                // show together (widgets being arranged push the windows aside).
                pushLayerGroup(m_windowGroup, "windows", layerPtrs, 7, tracking.HeadPose.ThePose, now);
                pushWidgetLayers(layerPtrs, 7, tracking.HeadPose.ThePose, now);
                if (toolbarReady) pushQuad(panelQuad, m_panel.chain(), Panel::kWidth, Panel::kHeight, toolbar);
                if (sheetReady) {
                    const auto [sheetW, sheetH] = sheetPixels(m_sheetShown);
                    pushQuad(gamesQuad, sheetChain, sheetW, sheetH, sheet);
                }
                if (noticeReady) pushQuad(noticeQuad, m_notice.chain(), NoticePanel::kWidth, NoticePanel::kHeight, notice);
                if (keyboardReady) {
                    pushQuad(keyboardQuad, m_keyboardPanel.chain(), KeyboardPanel::kWidth, KeyboardPanel::kHeight, keyboard);
                }
            } else {
                updateMipCopies();
                contentQuads.clear();
                for (size_t k = 0; k < shown.size() && k < targets.size(); ++k) {
                    if (const auto& srv = m_screens[shown[k]].mipSrv) {
                        contentQuads.push_back({targets[k].pose, targets[k].widthM, targets[k].heightM, srv.get()});
                    }
                }
                for (const auto& w : m_windowGroup.layers) contentQuads.push_back({w.worldPose, w.widthM, w.heightM, w.srv});
                m_widgetGroup.layers.clear();
                if (m_widgetsOk && (!m_widgetsHidden || arrangingNow)) m_widgets.layers(m_widgetGroup.layers);
                for (const auto& w : m_widgetGroup.layers) contentQuads.push_back({w.worldPose, w.widthM, w.heightM, w.srv});
                // Panels are closer than the screens, so drawing them last keeps the order right.
                if (toolbarReady) contentQuads.push_back({toolbar.pose, toolbar.widthM, toolbar.heightM, m_panel.srv()});
                if (sheetReady) contentQuads.push_back({sheet.pose, sheet.widthM, sheet.heightM, sheetSrv});
                if (noticeReady) contentQuads.push_back({notice.pose, notice.widthM, notice.heightM, m_notice.srv()});
                if (keyboardReady) {
                    contentQuads.push_back({keyboard.pose, keyboard.widthM, keyboard.heightM, m_keyboardPanel.srv()});
                }
                if (m_contentLayer.renderTexturedQuads(tracking.HeadPose.ThePose, now, contentQuads, contentLayer)) {
                    layerPtrs.push_back(&contentLayer.Header);
                }
            }

            // Lasers and controllers go last so they draw on top of the screens and panels.
            ribbons.clear();
            dots.clear();
            meshes.clear();
            buildPointerVisuals(ribbons, dots, meshes);
            if (arrangingNow) m_widgets.outlines(ribbons);
            if (m_windowsOk && !arrangingNow) m_windows.outlines(ribbons);
            if (m_eyeLayerOk &&
                m_eyeLayer.renderPrimitives(tracking.HeadPose.ThePose, now, ribbons, dots, meshes, pointerLayer)) {
                layerPtrs.push_back(&pointerLayer.Header);
            }
            pushHud(layerPtrs, tracking.HeadPose.ThePose, now);
        }

        // Screens hidden (in a game or not): pinned windows and the widgets.
        if (!(m_visible && m_anchorValid)) {
            m_windowGroup.layers.clear();
            if (m_windowsOk && !m_pinnedHidden) m_windows.layers(m_windowGroup.layers);
            pushLayerGroup(m_windowGroup, "windows", layerPtrs, 3, tracking.HeadPose.ThePose, now);  // + widgets, indicators
            pushWidgetLayers(layerPtrs, 2, tracking.HeadPose.ThePose, now);
            pushHud(layerPtrs, tracking.HeadPose.ThePose, now);
        }
        // Controller batteries are read only while the toolbar (and its clock) can be seen.
        m_batteries.setActive(m_visible && m_panelOk);

        // The runtime rejects an empty layer list, so submit a single disabled layer while hidden.
        static const pvrLayerHeader kDisabledLayer{pvrLayerType_Disabled, 0};
        if (layerPtrs.empty()) layerPtrs.push_back(&kDisabledLayer);
        const pvrResult endResult =
            pvr_endFrame(m_session, frameIndex, layerPtrs.data(), static_cast<unsigned>(layerPtrs.size()));
        if (endResult != pvr_success && shouldLog(endErrors)) {
            LOG("pvr_endFrame -> %d (frame %lld, %zu layers)", endResult, frameIndex, layerPtrs.size());
        }
        ++frameIndex;
        ++m_loopFrameCount;
    }
}

}  // namespace pd
