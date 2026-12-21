#include "windowhost.h"

#include <dwmapi.h>
#include <dxgi.h>

#include <algorithm>
#include <cmath>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "log.h"
#include "widgets/presets.h"  // readTextFile, writeTextFile

namespace pd {

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

namespace {
constexpr double kStateSeconds = 1.0;  // re-read titles, sizes, closed windows
constexpr double kMatchSeconds = 2.0;  // look for the windows of entries whose window is closed
constexpr double kBarLinger = 1.5;     // a window's bar stays this long after you stop pointing at it
constexpr float kMinWidthM = 0.1f, kMaxWidthM = 4.0f;
constexpr float kMinDistanceM = 0.3f, kMaxDistanceM = 5.0f;
constexpr float kPullTowardsYou = 0.15f;  // a window pulled out of a monitor comes this much closer
constexpr float kPlaceGap = 0.03f;        // radians between new windows and the screens / other windows

// Orientation that makes a quad (facing +Z) at `from` face `to`, upright.
Quat facing(Vec3 from, Vec3 to) {
    const Vec3 d = to - from;
    const float yaw = std::atan2(d.x, d.z);
    const float pitch = std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z));
    return quatFromAxisAngle({0, 1, 0}, yaw) * quatFromAxisAngle({1, 0, 0}, -pitch);
}

// Heading of a point seen from the origin, positive to the right.
float headingOf(Vec3 p) { return std::atan2(p.x, -p.z); }

bool windows11() {
    // DWMWA_VISIBLE_FRAME_BORDER_THICKNESS exists from Windows 11 on, with its rounded window corners.
    static const bool yes = [] {
        UINT thickness = 0;
        return SUCCEEDED(DwmGetWindowAttribute(GetDesktopWindow(), 37, &thickness, sizeof thickness)) ||
               SUCCEEDED(DwmGetWindowAttribute(GetShellWindow(), 37, &thickness, sizeof thickness));
    }();
    return yes;
}

std::wstring str(const JsonObject& o, const wchar_t* key) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::String) return {};
    return std::wstring(o.GetNamedString(key));
}
double num(const JsonObject& o, const wchar_t* key, double fallback) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::Number) return fallback;
    const double v = o.GetNamedNumber(key);
    return std::isfinite(v) ? v : fallback;
}
bool boolean(const JsonObject& o, const wchar_t* key, bool fallback) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::Boolean) return fallback;
    return o.GetNamedBoolean(key);
}
JsonArray numbers(std::initializer_list<float> values) {
    JsonArray a;
    for (const float v : values) a.Append(JsonValue::CreateNumberValue(v));
    return a;
}
bool readNumbers(const JsonObject& o, const wchar_t* key, float* out, int count) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::Array) return false;
    const auto a = o.GetNamedArray(key);
    if (static_cast<int>(a.Size()) != count) return false;
    for (int i = 0; i < count; ++i) {
        const auto v = a.GetAt(i);
        if (v.ValueType() != JsonValueType::Number || !std::isfinite(v.GetNumber())) return false;
        out[i] = static_cast<float>(v.GetNumber());
    }
    return true;
}
}  // namespace

WindowHost::WindowHost() = default;
WindowHost::~WindowHost() { shutdown(); }

bool WindowHost::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context,
                            const winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice& winrtDevice, bool srgb) {
    m_session = session;
    m_device = device;
    m_context = context;
    m_winrtDevice = winrtDevice;
    m_srgb = srgb;
    m_path = appDataDir() + L"\\windows.json";

    if (device) {
        D2D1_FACTORY_OPTIONS options{};
        winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory1), &options,
                                               m_d2dFactory.put_void()));
        winrt::com_ptr<IDXGIDevice> dxgi;
        winrt::check_hresult(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
        winrt::com_ptr<ID2D1Device> d2dDevice;
        winrt::check_hresult(m_d2dFactory->CreateDevice(dxgi.get(), d2dDevice.put()));
        winrt::check_hresult(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_d2d.put()));
    }
    if (session) {
        for (auto& slot : m_bars) slot.ok = slot.bar.initialize(session, device, context);
    }
    load();
    bindWindows(true);
    size_t open = 0;
    for (const auto& e : m_entries) open += e->hwnd ? 1 : 0;
    LOG("windows: %zu saved, %zu open", m_entries.size(), open);
    return true;
}

void WindowHost::shutdown() {
    if (m_saveAt >= 0) save();
    m_saveAt = -1;
    for (auto& e : m_entries) unbind(*e);
    m_entries.clear();
    for (auto& slot : m_bars) {
        slot.bar.shutdown();
        slot.ok = false;
    }
    m_d2d = nullptr;
    m_d2dFactory = nullptr;
}

// ---- Binding entries to open windows -----------------------------------------------------------------------

bool WindowHost::bind(Entry& e, HWND hwnd) {
    e.hwnd = hwnd;
    e.failed = false;
    DesktopWindow d;
    if (describeWindow(hwnd, d)) e.key = {d.exe, d.cls, d.title, d.panel};
    refreshWindowState(e);
    if (!m_winrtDevice || !m_d2d) return true;  // no device: tests
    try {
        e.capture = std::make_unique<GraphicsCapture>(m_winrtDevice, hwnd, L"window \"" + e.key.title + L"\"");
    } catch (const winrt::hresult_error& err) {
        LOG("windows: can't capture \"%ls\" (0x%08lx %ls)", e.key.title.c_str(), static_cast<unsigned long>(err.code()),
            err.message().c_str());
        e.failed = true;
        return false;
    }
    e.surface = std::make_unique<WindowSurface>();
    e.surface->initialize(m_session, m_device, m_context, m_d2d.get(), m_srgb);
    e.drawnOpacity = -1;
    return true;
}

void WindowHost::unbind(Entry& e) {
    e.capture.reset();
    e.surface.reset();
    e.hwnd = nullptr;
    e.failed = false;
    e.onDesktop = e.minimized = e.shown = false;
}

void WindowHost::refreshWindowState(Entry& e) {
    e.onDesktop = windowOnDesktop(e.hwnd);
    e.minimized = IsIconic(e.hwnd) != 0;
    RECT r{};
    if (!e.minimized && windowFrame(e.hwnd, r)) e.frame = r;
    const std::wstring title = windowTitle(e.hwnd);
    if (!title.empty() && title != e.key.title) {
        // Titles change all the time (tabs, unread counts): save the latest one without hurry.
        e.key.title = title;
        if (m_saveAt < 0) m_saveAt = m_frame.now + 30.0;
    }
    // The capture shows the window's corners square, with junk outside the rounding: cut them like DWM does.
    float radius = 0;
    if (windows11() && !IsZoomed(e.hwnd)) {
        DWORD preference = 0;  // DWMWA_WINDOW_CORNER_PREFERENCE: 1 = don't round, 3 = small
        DwmGetWindowAttribute(e.hwnd, 33, &preference, sizeof preference);
        radius = preference == 1 ? 0.0f : preference == 3 ? 4.0f : 8.0f;
    }
    const UINT dpi = GetDpiForWindow(e.hwnd);
    e.cornerPx = radius * static_cast<float>(dpi ? dpi : 96) / 96.0f;
}

void WindowHost::bindWindows(bool force) {
    const double now = m_frame.now;
    if (force || now >= m_nextState) {
        m_nextState = now + kStateSeconds;
        for (auto& e : m_entries) {
            if (!e->hwnd) continue;
            if (!IsWindow(e->hwnd)) {
                LOG("windows: \"%ls\" closed; it comes back when %ls opens it again", e->key.title.c_str(), e->key.exe.c_str());
                unbind(*e);
                force = true;
            } else {
                refreshWindowState(*e);
            }
        }
    }
    if (!force && now < m_nextBind) return;
    m_nextBind = now + kMatchSeconds;
    std::vector<size_t> waiting;
    std::vector<WindowKey> saved;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i]->hwnd) continue;
        waiting.push_back(i);
        saved.push_back(m_entries[i]->key);
    }
    if (waiting.empty()) return;
    const auto open = listDesktopWindows();
    std::vector<WindowKey> keys;
    std::vector<bool> taken;
    for (const auto& w : open) {
        keys.push_back({w.exe, w.cls, w.title, w.panel});
        taken.push_back(find(w.hwnd) >= 0);
    }
    const auto match = matchWindows(saved, keys, taken);
    for (size_t k = 0; k < waiting.size(); ++k) {
        if (match[k] < 0) continue;
        Entry& e = *m_entries[waiting[k]];
        LOG("windows: \"%ls\" (%ls) is open: showing it again", open[match[k]].title.c_str(), e.key.exe.c_str());
        bind(e, open[match[k]].hwnd);
    }
}

int WindowHost::find(HWND hwnd) const {
    if (!hwnd) return -1;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i]->hwnd == hwnd) return static_cast<int>(i);
    }
    return -1;
}

// ---- Per frame -------------------------------------------------------------------------------------------

float WindowHost::aspect(const Entry& e) const {
    if (e.surface && e.surface->content().cx > 0) {
        const SIZE c = e.surface->content();
        return static_cast<float>(c.cy) / static_cast<float>(c.cx);
    }
    const LONG w = e.frame.right - e.frame.left, h = e.frame.bottom - e.frame.top;
    return w > 0 && h > 0 ? static_cast<float>(h) / static_cast<float>(w) : 0.6f;
}

float WindowHost::opacityOf(const Entry& e) const { return kWindowOpacities[std::clamp(e.opacity, 0, kWindowOpacityCount - 1)]; }

void WindowHost::placeDefault(Entry& e) {
    const Frame& f = m_frame;
    const float px = static_cast<float>(std::max(1L, e.frame.right - e.frame.left));
    if (e.widthM <= 0) e.widthM = std::clamp(px * f.metersPerPixel, 0.25f, 2.0f);
    if (e.anchor == WindowAnchor::Head) {
        e.pose.position = {0.0f, -0.05f, -0.9f};
        e.pose.orientation = facing(e.pose.position, {0, 0, 0});
    } else {
        // Beside the screens, at their distance, clear of the other windows (also the closed ones' spots).
        const float d = std::clamp(f.screensDistance, 0.6f, 4.0f);
        std::vector<AngleSpan> taken;
        for (const auto& o : m_entries) {
            if (o.get() == &e || !o->placed || o->anchor != WindowAnchor::World) continue;
            const float dist = length(o->pose.position);
            if (dist < 0.05f) continue;
            const float a = headingOf(o->pose.position), half = std::atan(o->widthM * 0.5f / dist);
            taken.push_back({a - half, a + half});
        }
        const float a = placeBeside(f.screens, 2.0f * std::atan(e.widthM * 0.5f / d), kPlaceGap, taken);
        e.pose.position = {d * std::sin(a), f.screensY, -d * std::cos(a)};
        e.pose.orientation = facing(e.pose.position, {0, 0, 0});
    }
    e.placed = true;
    changed();
}

void WindowHost::updateImage(Entry& e) {
    const float opacity = opacityOf(e);
    winrt::com_ptr<ID3D11Texture2D> frame;
    SIZE size{};
    if (e.capture->takeFresh(frame, size)) {
        e.surface->setPaused(e.minimized);
        if (e.surface->draw(frame.get(), size, opacity, e.cornerPx, m_frame.now)) e.drawnOpacity = opacity;
        return;
    }
    // Minimized on the PC: Windows stops drawing it, so no frames come. Keep the last image, dimmed and labeled.
    if (e.surface->paused() != e.minimized && e.surface->hasImage()) {
        e.surface->setPaused(e.minimized);
        if (e.surface->redraw(opacity, m_frame.now)) e.drawnOpacity = opacity;
        return;
    }
    // No new frame: a still window sends none. Redraw for a new opacity, or once its new size has settled.
    const bool opacityChanged = std::fabs(opacity - e.drawnOpacity) > 0.001f;
    if ((opacityChanged || e.surface->settling()) && m_frame.now >= e.nextRedraw) {
        if (e.surface->redraw(opacity, m_frame.now)) e.drawnOpacity = opacity;
        e.nextRedraw = m_frame.now + 0.1;
    }
}

void WindowHost::update(const Frame& f) {
    m_frame = f;
    if (f.anchorValid) m_anchor = f.anchor;
    bindWindows(false);

    const bool canShow = f.headValid && f.anchorValid && !f.arranging;
    for (auto& ep : m_entries) {
        Entry& e = *ep;
        e.shown = false;
        if (!e.hwnd || !e.capture || !e.surface) continue;
        e.capture->poll();  // keeps the pool drained even while not shown
        if (!canShow || !e.onDesktop || !(f.overlayVisible || e.pinned)) continue;
        e.minimized = IsIconic(e.hwnd) != 0;  // every frame: the paused label comes and goes with it
        if (f.overlayVisible && !e.minimized) {
            RECT r{};
            if (windowFrame(e.hwnd, r)) e.frame = r;  // where clicks go: follow it closely
        }
        if (!e.placed) placeDefault(e);
        updateImage(e);
        if (!e.surface->hasImage()) continue;
        e.shown = true;
        e.heightM = e.widthM * aspect(e);
        e.world = compose(e.anchor == WindowAnchor::Head ? f.head : m_anchor, e.pose);
        if (f.recording) e.surface->updateMips();
    }

    assignBars();
    for (auto& slot : m_bars) {
        slot.ready = false;
        if (!slot.ok || slot.entry < 0) continue;
        const Entry& e = *m_entries[slot.entry];
        WindowBar::State s;
        s.title = e.key.title;
        s.pinned = e.pinned;
        s.minimized = e.minimized;
        for (int h = 0; h < 2; ++h) {
            if (m_grab[h].entry == slot.entry && m_grab[h].corner < 0) s.grabbed = true;
            if (m_hoverBar[h] == slot.entry && m_hoverElement[h] != BarElement::None) s.hover = m_hoverElement[h];
            if (m_press[h].entry == slot.entry) s.pressed = m_press[h].element;
        }
        slot.state = s;
        slot.ready = slot.bar.update(s);
    }

    if (m_saveAt >= 0 && f.now >= m_saveAt && !grabbing()) {
        m_saveAt = -1;
        save();
    }
}

bool WindowHost::wantComposited() const {
    for (const auto& e : m_entries) {
        if (e->pinned && e->hwnd && e->onDesktop && e->surface && e->surface->hasImage()) return true;
    }
    return false;
}

// ---- Bars and corners ------------------------------------------------------------------------------------

void WindowHost::assignBars() {
    const double now = m_frame.now;
    auto wanted = [&](int i) {
        if (i < 0 || i >= static_cast<int>(m_entries.size())) return false;
        const Entry& e = *m_entries[i];
        if (!m_frame.overlayVisible || !e.shown) return false;
        return now < e.barUntil || m_grab[0].entry == i || m_grab[1].entry == i || m_press[0].entry == i ||
               m_press[1].entry == i;
    };
    for (auto& slot : m_bars) {
        if (!wanted(slot.entry)) slot.entry = -1;
    }
    // Free slots go to the windows pointed at most recently.
    std::vector<int> order;
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        if (wanted(i) && m_bars[0].entry != i && m_bars[1].entry != i) order.push_back(i);
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) { return m_entries[a]->barUntil > m_entries[b]->barUntil; });
    for (const int i : order) {
        for (auto& slot : m_bars) {
            if (slot.ok && slot.entry < 0) {
                slot.entry = i;
                break;
            }
        }
    }
}

bool WindowHost::barShown(size_t i) const {
    for (const auto& slot : m_bars) {
        if (slot.entry == static_cast<int>(i) && slot.ready) return true;
    }
    return false;
}

PanelTarget WindowHost::barTarget(size_t i) const {
    const Entry& e = *m_entries[i];
    // Constant apparent size, whatever the distance.
    const float d = std::max(0.3f, length(e.world.position - m_frame.head.position));
    PanelTarget t;
    t.id = kWindowBarBase + static_cast<int>(i);
    t.enabled = barShown(i);
    t.heightM = std::clamp(0.034f * d, 0.02f, 0.09f);
    t.widthM = t.heightM * WindowBar::kWidth / WindowBar::kHeight;
    Pose local;
    local.position = {0, -e.heightM * 0.5f - t.heightM * 0.75f, 0.004f};
    t.pose = compose(e.world, local);
    return t;
}

PanelTarget WindowHost::cornerTarget(size_t i, int corner) const {
    const Entry& e = *m_entries[i];
    const float d = std::max(0.3f, length(e.world.position - m_frame.head.position));
    const float s = std::clamp(0.03f * d, 0.02f, 0.07f);
    const float sx = (corner & 1) ? 1.0f : -1.0f, sy = (corner & 2) ? -1.0f : 1.0f;
    PanelTarget t;
    t.id = kWindowCornerBase + static_cast<int>(i) * 4 + corner;
    t.enabled = barShown(i);
    t.widthM = t.heightM = s;
    // Just outside the window's corner (overlapping it a little), slightly in front so it wins the ray.
    Pose local;
    local.position = {sx * (e.widthM * 0.5f + s * 0.3f), sy * (e.heightM * 0.5f + s * 0.3f), 0.003f};
    t.pose = compose(e.world, local);
    return t;
}

void WindowHost::screenTargets(std::vector<ScreenTarget>& out) const {
    if (!m_frame.overlayVisible) return;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& e = *m_entries[i];
        if (!e.shown) continue;
        ScreenTarget t;
        t.pose = e.world;
        t.widthM = e.widthM;
        t.heightM = e.heightM;
        t.rect = {e.frame.left, e.frame.top, e.frame.right, e.frame.bottom, false};
        t.window = static_cast<int>(i);
        t.layer = 1 + static_cast<int>(i);  // drawn over the screens, later windows over earlier ones (layers())
        out.push_back(t);
    }
}

void WindowHost::panelTargets(std::vector<PanelTarget>& out) const {
    if (!m_frame.overlayVisible) return;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (!m_entries[i]->shown || !barShown(i)) continue;
        // Bars are drawn after every window's image, under the toolbar and sheet; corners go with them.
        PanelTarget bar = barTarget(i);
        bar.layer = PanelTarget::kUiLayer - 1;
        out.push_back(bar);
        for (int k = 0; k < 4; ++k) {
            PanelTarget corner = cornerTarget(i, k);
            corner.layer = PanelTarget::kUiLayer - 1;
            out.push_back(corner);
        }
    }
}

// ---- Input -----------------------------------------------------------------------------------------------

void WindowHost::startMove(int hand, int entry, const HandRay& ray, Vec3 center) {
    Grab& g = m_grab[hand];
    g = {};
    g.entry = entry;
    g.distance = std::max(0.1f, dot(center - ray.origin, ray.dir));
    g.offset = center - (ray.origin + ray.dir * g.distance);
}

bool WindowHost::pullOut(HWND hwnd, int hand, const HandRay& ray, const std::vector<ScreenTarget>& monitors) {
    const ScreenTarget* monitor = nullptr;
    for (const auto& m : monitors) {
        if (m.window < 0 && ray.pixelX >= m.rect.left && ray.pixelX < m.rect.right && ray.pixelY >= m.rect.top &&
            ray.pixelY < m.rect.bottom) {
            monitor = &m;
        }
    }
    if (!monitor) return false;
    int i = find(hwnd);
    if (i < 0) {
        auto e = std::make_unique<Entry>();
        if (!bind(*e, hwnd)) return false;
        m_entries.push_back(std::move(e));
        i = static_cast<int>(m_entries.size()) - 1;
        LOG("windows: pulled \"%ls\" (%ls) out of the screen", m_entries[i]->key.title.c_str(), m_entries[i]->key.exe.c_str());
    }
    Entry& e = *m_entries[i];
    if (!e.capture) return false;
    refreshWindowState(e);

    // Where the window is on that monitor, the same apparent size, a little closer.
    const float mpp = monitor->widthM / static_cast<float>(std::max(1L, monitor->rect.width()));
    const float cx = (e.frame.left + e.frame.right) * 0.5f, cy = (e.frame.top + e.frame.bottom) * 0.5f;
    const Vec3 local{(cx - (monitor->rect.left + monitor->rect.right) * 0.5f) * mpp,
                     ((monitor->rect.top + monitor->rect.bottom) * 0.5f - cy) * mpp, 0};
    const Pose& head = m_frame.head;
    Vec3 center = compose(monitor->pose, Pose{{}, local}).position;
    center = center + (head.position - center) * kPullTowardsYou;
    e.widthM = std::clamp(static_cast<float>(e.frame.right - e.frame.left) * mpp * (1.0f - kPullTowardsYou), kMinWidthM,
                          kMaxWidthM);
    const Pose world{facing(center, head.position), center};
    e.pose = compose(inverse(e.anchor == WindowAnchor::Head ? head : m_anchor), world);
    e.world = world;
    e.heightM = e.widthM * aspect(e);
    e.placed = true;
    e.barUntil = m_frame.now + kBarLinger;
    startMove(hand, i, ray, center);
    changed();
    return true;
}

WindowHost::Action WindowHost::handleInput(const HandRay rays[2], const pvrInputState& input,
                                           const std::vector<ScreenTarget>& monitors, const std::function<void(int)>& haptic) {
    Action action;
    const int count = static_cast<int>(m_entries.size());
    const Pose& head = m_frame.head;
    const float dt = m_frame.dt;
    for (int h = 0; h < 2; ++h) {
        const HandRay& r = rays[h];
        const int content = r.hit && r.window >= 0 && r.window < count ? r.window : -1;
        const int bar = r.onPanel && r.panelId >= kWindowBarBase && r.panelId < kWindowBarBase + count ? r.panelId - kWindowBarBase : -1;
        const int corner = r.onPanel && r.panelId >= kWindowCornerBase && r.panelId < kWindowCornerBase + count * 4
                               ? r.panelId - kWindowCornerBase
                               : -1;
        m_hoverBar[h] = bar;
        m_hoverElement[h] = bar >= 0 ? WindowBar::hitTest(r.panelU, r.panelV, m_entries[bar]->minimized) : BarElement::None;
        m_hoverCorner[h] = corner;
        m_hoverEntry[h] = content >= 0 ? content : bar >= 0 ? bar : corner >= 0 ? corner / 4 : -1;
        if (m_hoverEntry[h] >= 0) m_entries[m_hoverEntry[h]]->barUntil = m_frame.now + kBarLinger;
        // About to use a window that is partly off the screens: move it on first, or clicks there would miss.
        if (content != m_hoverContent[h]) {
            m_hoverContent[h] = content;
            if (content >= 0 && r.active) moveOntoScreen(m_entries[content]->hwnd);
        }

        Grab& g = m_grab[h];
        if (g.entry < 0 && m_press[h].entry < 0 && r.triggerPressed) {
            if (corner >= 0 && m_grab[1 - h].entry != corner / 4) {
                const Entry& e = *m_entries[corner / 4];
                float t, u, v;
                if (rayQuad(r.origin, r.dir, e.world, e.widthM, e.heightM, t, u, v)) {
                    g = {};
                    g.entry = corner / 4;
                    g.corner = corner % 4;
                    g.startWidth = e.widthM;
                    g.startX = (u - 0.5f) * e.widthM;
                    g.startY = (0.5f - v) * e.heightM;
                    haptic(h);
                }
            } else if (bar >= 0 && m_hoverElement[h] == BarElement::Grab && m_grab[1 - h].entry != bar) {
                startMove(h, bar, r, m_entries[bar]->world.position);
                haptic(h);
            } else if (bar >= 0 && m_hoverElement[h] != BarElement::None) {
                m_press[h] = {bar, m_hoverElement[h]};
                haptic(h);
            } else if (content >= 0 && r.grip && m_grab[1 - h].entry != content) {
                startMove(h, content, r, m_entries[content]->world.position);
                haptic(h);
            } else if (r.hit && r.window < 0 && r.grip) {
                const HWND w = windowAt({std::lround(r.pixelX), std::lround(r.pixelY)});
                if (w && pullOut(w, h, r, monitors)) haptic(h);
            }
        }

        // Bar buttons act on release, if still pointed at.
        if (m_press[h].entry >= 0 && (r.triggerReleased || !r.pressed)) {
            const Press p = m_press[h];
            m_press[h] = {};
            if (p.entry < count && bar == p.entry && m_hoverElement[h] == p.element) {
                switch (p.element) {
                    case BarElement::Pin: setPinned(static_cast<size_t>(p.entry), !m_entries[p.entry]->pinned); break;
                    case BarElement::Restore: restore(static_cast<size_t>(p.entry)); break;
                    case BarElement::Settings: action = {Action::Kind::OpenPage, static_cast<size_t>(p.entry)}; break;
                    case BarElement::Remove:
                        remove(static_cast<size_t>(p.entry));
                        return action;  // the indices moved
                    default: break;
                }
            }
        }

        if (g.entry < 0) continue;
        if (g.entry >= count || !r.tracked) {
            g = {};
            continue;
        }
        Entry& e = *m_entries[g.entry];
        if (g.corner >= 0) {
            // Resizing around the center: the grabbed corner follows the hand along the diagonal.
            float t, u, v;
            const float len2 = g.startX * g.startX + g.startY * g.startY;
            if (len2 > 1e-8f && rayQuad(r.origin, r.dir, e.world, e.widthM, e.heightM, t, u, v)) {
                const float x = (u - 0.5f) * e.widthM, y = (0.5f - v) * e.heightM;
                e.widthM = std::clamp(g.startWidth * (x * g.startX + y * g.startY) / len2, kMinWidthM, kMaxWidthM);
                e.heightM = e.widthM * aspect(e);
            }
        } else {
            // Stick: up / down = size, left / right = distance (right pushes it away).
            const float sx = std::fabs(input.JoyStick[h].x) > 0.25f ? input.JoyStick[h].x : 0.0f;
            const float sy = std::fabs(input.JoyStick[h].y) > 0.25f ? input.JoyStick[h].y : 0.0f;
            e.widthM = std::clamp(e.widthM * std::exp(sy * dt * 1.2f), kMinWidthM, kMaxWidthM);
            g.distance = std::clamp(g.distance * std::exp(sx * dt * 1.2f), kMinDistanceM, kMaxDistanceM);
            Pose world;
            world.position = r.origin + r.dir * g.distance + g.offset;
            world.orientation = facing(world.position, head.position);
            e.pose = compose(inverse(e.anchor == WindowAnchor::Head ? head : m_anchor), world);
            e.placed = true;
            e.world = world;
            e.heightM = e.widthM * aspect(e);
        }
        e.barUntil = m_frame.now + kBarLinger;
        if (r.triggerReleased || !r.pressed) {
            g = {};
            haptic(h);
            changed();
        }
    }
    return action;
}

// ---- Drawing ---------------------------------------------------------------------------------------------

void WindowHost::layers(std::vector<QuadLayer>& out) const {
    const Pose toHead = inverse(m_frame.head);
    for (const auto& ep : m_entries) {
        const Entry& e = *ep;
        if (!e.shown) continue;
        QuadLayer l;
        l.chain = e.surface->chain();
        l.srv = m_frame.recording && e.surface->mipSrv() ? e.surface->mipSrv() : e.surface->srv();
        l.width = e.surface->width();
        l.height = e.surface->height();
        l.worldPose = e.world;
        l.headLocked = e.anchor == WindowAnchor::Head;
        l.pose = l.headLocked ? e.pose : e.world;
        l.widthM = e.widthM;
        l.heightM = e.heightM;
        out.push_back(l);
    }
    for (const auto& slot : m_bars) {
        if (!slot.ready || slot.entry < 0 || !m_entries[slot.entry]->shown) continue;
        const PanelTarget t = barTarget(static_cast<size_t>(slot.entry));
        QuadLayer l;
        l.chain = slot.bar.chain();
        l.srv = slot.bar.srv();
        l.width = WindowBar::kWidth;
        l.height = WindowBar::kHeight;
        l.worldPose = t.pose;
        l.headLocked = m_entries[slot.entry]->anchor == WindowAnchor::Head;
        l.pose = l.headLocked ? compose(toHead, t.pose) : t.pose;
        l.widthM = t.widthM;
        l.heightM = t.heightM;
        out.push_back(l);
    }
}

void WindowHost::outlines(std::vector<Ribbon>& out) const {
    if (!m_frame.overlayVisible) return;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& e = *m_entries[i];
        if (!e.shown || !barShown(i)) continue;
        const int idx = static_cast<int>(i);
        const float d = std::max(0.3f, length(e.world.position - m_frame.head.position));
        const float arm = std::clamp(0.03f * d, 0.02f, 0.07f) * 0.8f;
        const float w = e.widthM * 0.5f + 0.006f, h = e.heightM * 0.5f + 0.006f;
        const Vec3 corners[4] = {{-w, h, 0.002f}, {w, h, 0.002f}, {-w, -h, 0.002f}, {w, -h, 0.002f}};
        for (int k = 0; k < 4; ++k) {
            bool active = false;
            for (int hand = 0; hand < 2; ++hand) {
                if (m_grab[hand].entry == idx && m_grab[hand].corner == k) active = true;
                if (m_grab[hand].entry < 0 && m_hoverCorner[hand] == idx * 4 + k) active = true;
            }
            const Color c = active ? Color{0.45f, 0.75f, 1.0f, 0.95f} : Color{1, 1, 1, 0.45f};
            const Vec3& at = corners[k];
            const float sx = at.x < 0 ? 1.0f : -1.0f, sy = at.y < 0 ? 1.0f : -1.0f;
            const Vec3 a = compose(e.world, Pose{{}, at}).position;
            const Vec3 bx = compose(e.world, Pose{{}, {at.x + sx * arm, at.y, at.z}}).position;
            const Vec3 by = compose(e.world, Pose{{}, {at.x, at.y + sy * arm, at.z}}).position;
            const float width = active ? 0.0045f : 0.003f;
            out.push_back({a, bx, width, c, {c.r, c.g, c.b, c.a * 0.25f}});
            out.push_back({a, by, width, c, {c.r, c.g, c.b, c.a * 0.25f}});
        }
    }
}

// ---- The Windows sheet -----------------------------------------------------------------------------------

WindowHost::Info WindowHost::info(size_t i) const {
    Info out;
    if (i >= m_entries.size()) return out;
    const Entry& e = *m_entries[i];
    out.title = e.key.title;
    out.exe = e.key.exe;
    out.present = e.hwnd != nullptr;
    out.onDesktop = e.onDesktop;
    out.minimized = e.minimized;
    out.failed = e.failed;
    out.pinned = e.pinned;
    out.anchor = e.anchor;
    out.opacity = e.opacity;
    return out;
}

void WindowHost::refreshOpenWindows() { m_open = listDesktopWindows(); }

void WindowHost::restore(size_t i) {
    if (i >= m_entries.size() || !m_entries[i]->hwnd) return;
    const HWND hwnd = m_entries[i]->hwnd;
    // Like adding a minimized window: back on the desktop without taking the focus (a game keeps it).
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    LOG("windows: restored \"%ls\" on the desktop", m_entries[i]->key.title.c_str());
}

bool WindowHost::add(HWND hwnd) {
    if (find(hwnd) >= 0) return false;
    DesktopWindow d;
    if (!describeWindow(hwnd, d)) return false;
    // A minimized window sends no frames: bring it back (without taking the focus).
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    auto e = std::make_unique<Entry>();
    if (!bind(*e, hwnd)) return false;
    LOG("windows: added \"%ls\" (%ls)", e->key.title.c_str(), e->key.exe.c_str());
    m_entries.push_back(std::move(e));
    changed();
    return true;
}

void WindowHost::remove(size_t i) {
    if (i >= m_entries.size()) return;
    LOG("windows: removed \"%ls\" (%ls)", m_entries[i]->key.title.c_str(), m_entries[i]->key.exe.c_str());
    unbind(*m_entries[i]);
    m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(i));
    for (int h = 0; h < 2; ++h) {
        m_grab[h] = {};
        m_press[h] = {};
        m_hoverEntry[h] = m_hoverBar[h] = m_hoverCorner[h] = m_hoverContent[h] = -1;
        m_hoverElement[h] = BarElement::None;
    }
    for (auto& slot : m_bars) {
        slot.entry = -1;
        slot.ready = false;
    }
    changed();
}

void WindowHost::setPinned(size_t i, bool pinned) {
    if (i >= m_entries.size()) return;
    m_entries[i]->pinned = pinned;
    LOG("windows: \"%ls\" %s", m_entries[i]->key.title.c_str(), pinned ? "pinned (shows over games)" : "unpinned");
    changed();
}

void WindowHost::setAnchor(size_t i, WindowAnchor anchor) {
    if (i >= m_entries.size()) return;
    Entry& e = *m_entries[i];
    if (e.anchor == anchor) return;
    // Keep it where it is now, expressed relative to the new anchor.
    if (e.placed && e.shown) {
        e.pose = compose(inverse(anchor == WindowAnchor::Head ? m_frame.head : m_anchor), e.world);
    } else {
        e.placed = false;
    }
    e.anchor = anchor;
    changed();
}

void WindowHost::setOpacity(size_t i, int index) {
    if (i >= m_entries.size()) return;
    m_entries[i]->opacity = std::clamp(index, 0, kWindowOpacityCount - 1);
    changed();
}

void WindowHost::resetPlacement(size_t i) {
    if (i >= m_entries.size()) return;
    Entry& e = *m_entries[i];
    e.anchor = WindowAnchor::World;
    e.placed = false;
    e.widthM = 0;
    changed();
}

void WindowHost::showOnDesktop(size_t i) {
    if (i < m_entries.size() && m_entries[i]->hwnd) focusWindow(m_entries[i]->hwnd);
}

// ---- Saving ----------------------------------------------------------------------------------------------

void WindowHost::changed() {
    if (m_saveAt < 0) m_saveAt = m_frame.now + 1.0;
}

void WindowHost::save() {
    JsonArray list;
    for (const auto& ep : m_entries) {
        const Entry& e = *ep;
        JsonObject j;
        j.SetNamedValue(L"exe", JsonValue::CreateStringValue(e.key.exe));
        j.SetNamedValue(L"class", JsonValue::CreateStringValue(e.key.cls));
        j.SetNamedValue(L"title", JsonValue::CreateStringValue(e.key.title));
        if (e.key.panel) j.SetNamedValue(L"panel", JsonValue::CreateBooleanValue(true));
        j.SetNamedValue(L"pinned", JsonValue::CreateBooleanValue(e.pinned));
        j.SetNamedValue(L"anchor", JsonValue::CreateStringValue(e.anchor == WindowAnchor::Head ? L"head" : L"world"));
        if (e.placed) {
            j.SetNamedValue(L"position", numbers({e.pose.position.x, e.pose.position.y, e.pose.position.z}));
            j.SetNamedValue(L"orientation",
                            numbers({e.pose.orientation.x, e.pose.orientation.y, e.pose.orientation.z, e.pose.orientation.w}));
        }
        if (e.widthM > 0) j.SetNamedValue(L"width", JsonValue::CreateNumberValue(e.widthM));
        j.SetNamedValue(L"opacity", JsonValue::CreateNumberValue(opacityOf(e)));
        list.Append(j);
    }
    JsonObject root;
    // Positions are relative to the recentered pose (where you looked when you last held Home), or the head.
    root.SetNamedValue(L"positions", JsonValue::CreateStringValue(L"recentered"));
    root.SetNamedValue(L"windows", list);
    if (!widgets::writeTextFile(m_path, winrt::to_string(root.Stringify()))) LOG("windows: couldn't save %ls", m_path.c_str());
}

void WindowHost::load() {
    const std::string text = widgets::readTextFile(m_path);
    if (text.empty()) return;
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(text), root) || !root.HasKey(L"windows") ||
        root.GetNamedValue(L"windows").ValueType() != JsonValueType::Array) {
        LOG("windows: %ls is not valid, ignoring it", m_path.c_str());
        return;
    }
    for (const auto& v : root.GetNamedArray(L"windows")) {
        if (v.ValueType() != JsonValueType::Object) continue;
        const JsonObject j = v.GetObject();
        auto e = std::make_unique<Entry>();
        e->key = {str(j, L"exe"), str(j, L"class"), str(j, L"title"), boolean(j, L"panel", false)};
        if (e->key.exe.empty() && e->key.title.empty()) continue;
        for (auto& c : e->key.exe) c = static_cast<wchar_t>(towlower(c));
        e->pinned = boolean(j, L"pinned", false);
        e->anchor = str(j, L"anchor") == L"head" ? WindowAnchor::Head : WindowAnchor::World;
        float p[3], q[4];
        if (readNumbers(j, L"position", p, 3) && readNumbers(j, L"orientation", q, 4)) {
            e->pose.position = {p[0], p[1], p[2]};
            const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            if (len > 1e-3f) {
                e->pose.orientation = {q[0] / len, q[1] / len, q[2] / len, q[3] / len};
                e->placed = true;
            }
        }
        const float width = static_cast<float>(num(j, L"width", 0));
        e->widthM = width > 0 ? std::clamp(width, kMinWidthM, kMaxWidthM) : 0.0f;
        // The nearest of the offered opacities.
        const float opacity = static_cast<float>(num(j, L"opacity", 1));
        int best = 0;
        for (int k = 1; k < kWindowOpacityCount; ++k) {
            if (std::fabs(kWindowOpacities[k] - opacity) < std::fabs(kWindowOpacities[best] - opacity)) best = k;
        }
        e->opacity = best;
        m_entries.push_back(std::move(e));
    }
}

}  // namespace pd
