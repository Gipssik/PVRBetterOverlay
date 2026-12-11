#include "widgets/widgethost.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "log.h"
#include "pvrbo_plugin.h"
#include "sim/simdemo.h"

namespace pd::widgets {

namespace {
constexpr float kFadeSeconds = 0.25f;
constexpr float kMinWidthM = 0.06f, kMaxWidthM = 1.5f;
constexpr float kMinDistanceM = 0.2f, kMaxDistanceM = 3.0f;
constexpr float kGazeFull = 0.21f, kGazeDim = 0.45f;  // radians off the view center: full .. dimmed
constexpr float kGazeDimmed = 0.4f;

// Orientation that makes a quad (facing +Z) at `from` face `to`, upright.
Quat facing(Vec3 from, Vec3 to) {
    const Vec3 d = to - from;
    const float yaw = std::atan2(d.x, d.z);
    const float pitch = std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z));
    return quatFromAxisAngle({0, 1, 0}, yaw) * quatFromAxisAngle({1, 0, 0}, -pitch);
}

float smooth(float t) { return t * t * (3 - 2 * t); }

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}
}  // namespace

WidgetHost::WidgetHost() = default;
WidgetHost::~WidgetHost() { shutdown(); }

bool WidgetHost::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    m_session = session;
    m_device = device;
    m_context = context;
    m_dir = appDataDir() + L"\\widgets";
    m_presetDir = m_dir + L"\\presets";
    m_pluginDir = appDataDir() + L"\\plugins";
    CreateDirectoryW(m_dir.c_str(), nullptr);
    CreateDirectoryW(m_presetDir.c_str(), nullptr);

    m_builtins = makeRacingWidgets();
    stateFromJson(readTextFile(m_dir + L"\\widgets.json"), m_state);
    m_plugins.scan(m_pluginDir);
    for (const auto& m : m_plugins.plugins()) {
        if (pluginEnabled(m.id)) m_plugins.setEnabled(m.id, true);
    }
    rebuildEntries();

    loadPresetList();
    if (m_presetNames.empty()) {
        // First run: a few widgets everyone racing wants. They only show while driving.
        m_preset = {};
        m_preset.name = L"Default";
        for (const char* id : {"delta", "relative", "gear", "radar"}) {
            m_preset.widgets[std::string(kBuiltinPluginId) + "/" + id].enabled = true;
        }
        savePreset();
        loadPresetList();
        m_state.activePreset = m_preset.name;
        saveState();
    } else if (!loadPreset(m_state.activePreset) && !loadPreset(m_presetNames.front())) {
        m_preset = {};
        m_preset.name = m_presetNames.front();
    }
    LOG("widgets: %zu widgets, preset \"%ls\", %zu presets", m_entries.size(), m_preset.name.c_str(), m_presetNames.size());
    return true;
}

void WidgetHost::shutdown() {
    if (m_saveAt >= 0) savePreset();
    m_saveAt = -1;
    m_sim.setActive(false);
    for (auto& e : m_entries) {
        if (e->surface) e->surface->shutdown();
    }
    m_entries.clear();
}

void WidgetHost::rebuildEntries() {
    std::vector<std::unique_ptr<Entry>> old = std::move(m_entries);
    m_entries.clear();
    auto add = [&](const std::string& pluginId, const std::wstring& pluginName, const WidgetInfo& info, Widget* builtin) {
        const std::string key = pluginId + "/" + info.id;
        std::unique_ptr<Entry> e;
        for (auto& o : old) {
            if (o && o->key == key) e = std::move(o);  // keep its surface and state
        }
        if (!e) e = std::make_unique<Entry>();
        if (e->surface && !builtin && (e->width != info.width || e->height != info.height)) {
            e->surface->shutdown();
            e->surface.reset();
            e->hasImage = false;
            e->bitmap = nullptr;
        }
        e->key = key;
        e->pluginId = pluginId;
        e->pluginName = pluginName;
        e->info = info;
        e->builtin = builtin;
        m_entries.push_back(std::move(e));
    };
    for (const auto& w : m_builtins) add(kBuiltinPluginId, L"Sim racing", w->info(), w.get());
    for (const auto& m : m_plugins.plugins()) {
        for (const auto& w : m.widgets) add(m.id, m.name, w, nullptr);
    }
    for (auto& o : old) {
        if (o && o->surface) o->surface->shutdown();
    }
    for (auto& g : m_grab) g = {};
    m_hover[0] = m_hover[1] = -1;
    m_hoverPart[0] = m_hoverPart[1] = kBody;
}

int WidgetHost::find(const std::string& key) const {
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i]->key == key) return static_cast<int>(i);
    }
    return -1;
}

Placement& WidgetHost::placementRef(const Entry& e) { return m_preset.widgets[e.key]; }

const Placement& WidgetHost::placement(size_t i) const {
    static const Placement kNone;
    const auto it = m_preset.widgets.find(m_entries[i]->key);
    return it == m_preset.widgets.end() ? kNone : it->second;
}

std::vector<int> WidgetHost::optionsFor(const Entry& e, const Placement& p) const {
    std::vector<int> out = defaultOptions(e.info);
    for (size_t k = 0; k < e.info.options.size(); ++k) {
        const auto it = p.options.find(e.info.options[k].key);
        if (it != p.options.end() && it->second >= 0 && it->second < static_cast<int>(e.info.options[k].choices.size())) {
            out[k] = it->second;
        }
    }
    return out;
}

void WidgetHost::placeDefault(Entry& e, Placement& p) {
    // The same spot relative to the head (head widgets) or to the recentered pose (cockpit widgets): in front,
    // facing you.
    const Vec3 local{e.info.defaultRight, e.info.defaultUp, -e.info.defaultForward};
    if (p.widthM <= 0) p.widthM = std::clamp(e.info.defaultWidthM, kMinWidthM, kMaxWidthM);
    p.pose.position = local;
    p.pose.orientation = facing(local, {0, 0, 0});
    p.placed = true;
    changed();
}

// ---- Per frame -------------------------------------------------------------------------------------------

void WidgetHost::update(const Frame& f) {
    m_now = f.now;
    m_head = f.head;
    if (f.anchorValid) m_anchor = f.anchor;
    m_arranging = f.arranging;
    m_plugins.tick(f.now);

    // A preset linked to the game that just came to the front.
    if (f.gameExe != m_lastGame) {
        m_lastGame = f.gameExe;
        if (!f.gameExe.empty() && !f.arranging && lower(m_preset.game) != f.gameExe) {
            for (const auto& name : m_presetNames) {
                Preset p;
                if (presetFromJson(readTextFile(m_presetDir + L"\\" + presetFileName(name)), p) && lower(p.game) == f.gameExe) {
                    LOG("widgets: %ls is in front, switching to preset \"%ls\"", f.gameExe.c_str(), name.c_str());
                    activatePreset(name);
                    break;
                }
            }
        }
    }

    // The sim reader runs while a racing widget is on.
    bool wantSim = false;
    if (pluginEnabled(kBuiltinPluginId)) {
        for (size_t i = 0; i < m_entries.size(); ++i) {
            if (m_entries[i]->builtin && placement(i).enabled) wantSim = true;
        }
    }
    m_sim.setActive(wantSim);
    const auto pub = m_sim.latest();
    const bool driving = pub->snapshot.onTrack;
    const bool demo = f.arranging && !driving;
    if (demo) sim::makeDemo(f.now, m_demo, m_demoDerived);
    if (demo) m_demo.sampledAt = sim::steadySeconds();
    const sim::Snapshot& snap = demo ? m_demo : pub->snapshot;
    const sim::Derived& derived = demo ? m_demoDerived : pub->derived;
    const uint64_t version = demo ? static_cast<uint64_t>(f.now * 1000) : pub->snapshot.version;

    const Vec3 forward = rotate(f.head.orientation, {0, 0, -1});
    bool composited = false;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        Entry& e = *m_entries[i];
        const bool pluginOn = pluginEnabled(e.pluginId);
        const auto it = m_preset.widgets.find(e.key);
        const bool enabled = pluginOn && it != m_preset.widgets.end() && it->second.enabled;
        const bool hasData = !e.info.needsSim || driving;
        e.wanted = enabled && f.headValid && (f.arranging || (!f.overlayVisible && hasData));
        if (enabled && !f.overlayVisible && (hasData || !e.info.needsSim)) composited = true;
        if (pluginOn && !e.builtin) {
            uint32_t flags = 0;
            if (e.wanted) flags |= PVRBO_SHOWN;
            if (f.arranging) flags |= PVRBO_EDITING;
            if (driving) flags |= PVRBO_DRIVING;
            m_plugins.setFlags(e.pluginId, e.info.id, flags);
        }

        const float step = f.dt / kFadeSeconds;
        e.fade = std::clamp(e.fade + (e.wanted ? step : -step), 0.0f, 1.0f);
        if (e.fade <= 0) continue;
        composited = true;
        Placement& p = placementRef(e);
        if (!p.placed) placeDefault(e, p);
        if (p.widthM <= 0) p.widthM = std::clamp(e.info.defaultWidthM, kMinWidthM, kMaxWidthM);

        // How big: the canvas can follow the options (a built-in widget's variants).
        const auto options = optionsFor(e, p);
        int cw = e.info.width, ch = e.info.height;
        if (e.builtin) e.builtin->canvasSize(options, cw, ch);
        cw = std::clamp(cw, 16, 4096);
        ch = std::clamp(ch, 16, 4096);
        if (e.surface && (cw != e.width || ch != e.height)) {
            e.surface->shutdown();
            e.surface.reset();
            e.hasImage = false;
            e.bitmap = nullptr;
            e.surfaceFailed = false;
        }
        e.width = cw;
        e.height = ch;

        // Where it is.
        fitSize(e, p);
        e.headLocked = p.anchor == Anchor::Head;
        e.world = compose(e.headLocked ? f.head : m_anchor, p.pose);

        // Gaze dimming: full while looked at, fading to kGazeDimmed further out.
        float gazeTarget = 1;
        if (m_preset.gazeDim && !f.arranging) {
            const Vec3 to = e.world.position - f.head.position;
            const float len = length(to);
            if (len > 1e-3f) {
                const float angle = std::acos(std::clamp(dot(forward, to * (1 / len)), -1.0f, 1.0f));
                const float t = std::clamp((angle - kGazeFull) / (kGazeDim - kGazeFull), 0.0f, 1.0f);
                gazeTarget = 1 - (1 - kGazeDimmed) * smooth(t);
            }
        }
        e.gaze += (gazeTarget - e.gaze) * (1 - std::exp(-f.dt * 6));

        float opacity = kOpacities[std::clamp(p.opacity, 0, kOpacityCount - 1)] * smooth(e.fade) * e.gaze;
        opacity = std::round(opacity * 40) / 40;  // fewer redraws while fading

        if (!e.surface && !e.surfaceFailed) {
            e.surface = std::make_unique<UiSurface>();
            if (!e.surface->initialize(m_session, m_device, m_context, e.width, e.height)) {
                LOG("widgets: no surface for %s", e.key.c_str());
                e.surface.reset();
                e.surfaceFailed = true;
            }
        }
        if (!e.surface) continue;

        if (!e.builtin && m_plugins.takeFrame(e.pluginId, e.info.id, e.frameSeq, e.pixels)) {
            e.haveFrame = true;
            e.newFrame = true;
        }
        const int style = static_cast<int>(m_preset.style);
        const int overlay = f.arranging ? overlayState(i, p) : -1;
        bool redraw = !e.hasImage || std::fabs(opacity - e.drawnOpacity) > 0.001f || style != e.drawnStyle ||
                      options != e.drawnOptions || e.newFrame || overlay != e.drawnOverlay;
        if (e.builtin && (version != e.drawnVersion || e.info.animated) && f.now >= e.nextDraw) redraw = true;
        if (!e.builtin && !e.haveFrame && f.arranging != (e.drawnVersion == 1)) redraw = true;  // placeholder
        if (!redraw) continue;
        const DrawContext ctx{snap, derived, options, f.now};
        draw(e, p, ctx, opacity, f.arranging, overlay);
        e.drawnOverlay = overlay;
        e.drawnOpacity = opacity;
        e.drawnStyle = style;
        e.drawnOptions = options;
        e.drawnVersion = e.builtin ? version : (f.arranging ? 1 : 0);
        e.nextDraw = f.now + 1.0 / std::max(1.0f, e.info.updateHz);
        e.newFrame = false;
    }
    m_composited = composited;

    if (m_saveAt >= 0 && f.now >= m_saveAt && !grabbing()) {
        m_saveAt = -1;
        savePreset();
    }
}

void WidgetHost::draw(Entry& e, const Placement&, const DrawContext& ctx, float opacity, bool arranging, int overlay) {
    Canvas cv(*e.surface);
    if (e.builtin) {
        cv.begin(m_preset.style, opacity);
        e.builtin->draw(cv, ctx);
        cv.dropOpacity();
        if (overlay >= 0) drawOverlay(cv, e, overlay);
        e.hasImage = cv.end() || e.hasImage;
        return;
    }
    if (e.haveFrame) {
        // The plugin's own pixels (premultiplied BGRA), faded like ours.
        auto* d2d = e.surface->d2d();
        const UINT32 stride = static_cast<UINT32>(e.info.width) * 4;
        if (!e.bitmap) {
            const auto props =
                D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            d2d->CreateBitmap({static_cast<UINT32>(e.info.width), static_cast<UINT32>(e.info.height)}, e.pixels.data(), stride,
                              &props, e.bitmap.put());
        } else if (e.newFrame) {
            e.bitmap->CopyFromMemory(nullptr, e.pixels.data(), stride);
        }
        e.surface->beginDraw();
        if (e.bitmap) {
            d2d->DrawBitmap(e.bitmap.get(), {0, 0, static_cast<float>(e.info.width), static_cast<float>(e.info.height)}, opacity,
                            D2D1_INTERPOLATION_MODE_LINEAR);
        }
        if (overlay >= 0) drawOverlay(cv, e, overlay);
        e.hasImage = e.surface->endDraw() || e.hasImage;
        return;
    }
    // Nothing from the plugin yet: a placeholder while arranging, so it can still be placed.
    cv.begin(m_preset.style, arranging ? opacity : 0.0f);
    const float w = cv.width(), h = cv.height();
    cv.plate({0, 0, w, h});
    const float size = std::clamp(h * 0.16f, 16.0f, 40.0f);
    cv.text(e.info.name, {24, h * 0.5f - size * 1.3f, w - 24, h * 0.5f}, size, colors::kText, Align::Center);
    const auto status = m_plugins.statusText(e.pluginId);
    cv.text(status == L"Running" ? L"Waiting for the plugin…" : status, {24, h * 0.5f, w - 24, h * 0.5f + size * 1.2f},
            size * 0.7f, colors::kDim, Align::Center);
    cv.dropOpacity();
    if (overlay >= 0) drawOverlay(cv, e, overlay);
    e.hasImage = cv.end() || e.hasImage;
}

void WidgetHost::fitSize(Entry& e, const Placement& p) const {
    // The same pixels per meter in every variant: `widthM` is the width of info.width pixels.
    const float w = static_cast<float>(e.width > 0 ? e.width : e.info.width);
    const float h = static_cast<float>(e.height > 0 ? e.height : e.info.height);
    e.widthM = p.widthM * w / static_cast<float>(std::max(1, e.info.width));
    e.heightM = e.widthM * h / w;
}

float WidgetHost::cornerSize(const Entry& e) const {
    return std::clamp(std::min(e.widthM, e.heightM) * 0.22f, 0.012f, 0.035f);
}

bool WidgetHost::sizeChanged(const Placement& p, const Entry& e) const {
    const float def = std::clamp(e.info.defaultWidthM, kMinWidthM, kMaxWidthM);
    return std::fabs(p.widthM - def) > def * 0.01f;
}

D2D1_RECT_F WidgetHost::resetRect(const Entry& e) const {
    const float pxPerM = e.widthM > 0 ? e.width / e.widthM : 1;
    const float w = std::min(0.06f, e.widthM * 0.8f) * pxPerM;
    const float h = std::min(0.018f, e.heightM * 0.3f) * pxPerM;
    const float top = std::min(0.008f, e.heightM * 0.05f) * pxPerM;
    const float mid = e.width * 0.5f;
    return {mid - w / 2, top, mid + w / 2, top + h};
}

int WidgetHost::partAt(size_t i, float u, float v) const {
    const Entry& e = *m_entries[i];
    const float x = (u - 0.5f) * e.widthM, y = (0.5f - v) * e.heightM;
    const float cs = cornerSize(e);
    if (std::fabs(x) > e.widthM / 2 - cs && std::fabs(y) > e.heightM / 2 - cs) return kCorner0 + (x > 0 ? 1 : 0) + (y < 0 ? 2 : 0);
    if (sizeChanged(placement(i), e)) {
        const D2D1_RECT_F r = resetRect(e);
        const float px = u * e.width, py = v * e.height;
        if (px >= r.left && px <= r.right && py >= r.top && py <= r.bottom) return kReset;
    }
    return kBody;
}

// What the marks over a widget show, as a number that changes whenever they need drawing again.
int WidgetHost::overlayState(size_t i, const Placement& p) const {
    const Entry& e = *m_entries[i];
    const int idx = static_cast<int>(i);
    int state = 1;
    for (int h = 0; h < 2; ++h) {
        if (m_grab[h].entry == idx && m_grab[h].corner >= 0) {
            return 8 | (static_cast<int>(std::lround(e.widthM * 100)) << 4);  // resizing: the size in cm
        }
        if (m_hover[h] == idx && m_hoverPart[h] == kReset) state |= 4;
    }
    if (!p.locked && sizeChanged(p, e)) state |= 2;
    return state;
}

void WidgetHost::drawOverlay(Canvas& cv, const Entry& e, int state) const {
    const bool resizing = (state & 8) != 0, showReset = (state & 2) != 0, hover = (state & 4) != 0;
    if (!resizing && !showReset) return;
    const D2D1_RECT_F r = resetRect(e);
    const float h = r.bottom - r.top;
    Rgba back{0.05f, 0.06f, 0.07f, 0.88f};
    if (hover) back = cv.accent().withAlpha(0.95f);
    cv.fill(r, back, h / 2);
    cv.outline(r, {1, 1, 1, 0.25f}, std::max(1.0f, h * 0.04f), h / 2);
    wchar_t label[32] = L"Reset size";
    if (resizing) swprintf(label, 32, L"%.0f cm", e.widthM * 100);
    cv.text(label, r, h * 0.52f, colors::kText, Align::Center, Font::Label, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

bool WidgetHost::wantComposited() const { return m_composited; }

void WidgetHost::layers(std::vector<WidgetLayer>& out) const {
    for (const auto& e : m_entries) {
        if (e->fade <= 0 || !e->hasImage || !e->surface) continue;
        WidgetLayer l;
        l.chain = e->surface->chain();
        l.srv = e->surface->srv();
        l.width = e->width;
        l.height = e->height;
        l.worldPose = e->world;
        l.headLocked = e->headLocked;
        if (l.headLocked) {
            const auto it = m_preset.widgets.find(e->key);
            l.pose = it != m_preset.widgets.end() ? it->second.pose : Pose{};
        } else {
            l.pose = e->world;
        }
        l.widthM = e->widthM;
        l.heightM = e->heightM;
        out.push_back(l);
    }
}

// ---- Arranging -------------------------------------------------------------------------------------------

void WidgetHost::targets(std::vector<PanelTarget>& out) const {
    if (!m_arranging) return;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& e = *m_entries[i];
        if (!e.wanted || e.fade < 0.5f) continue;
        PanelTarget t;
        t.id = kWidgetTargetBase + static_cast<int>(i);
        t.enabled = true;
        t.pose = e.world;
        t.widthM = e.widthM;
        t.heightM = e.heightM;
        out.push_back(t);
    }
}

void WidgetHost::handleArranging(const HandRay rays[2], const pvrInputState& input, const Pose& head, float dt,
                                 const std::function<void(int)>& haptic) {
    for (int h = 0; h < 2; ++h) {
        const HandRay& r = rays[h];
        const int count = static_cast<int>(m_entries.size());
        m_hover[h] = r.onPanel && r.panelId >= kWidgetTargetBase && r.panelId - kWidgetTargetBase < count
                         ? r.panelId - kWidgetTargetBase
                         : -1;
        m_hoverPart[h] = m_hover[h] >= 0 ? partAt(static_cast<size_t>(m_hover[h]), r.panelU, r.panelV) : kBody;
        Grab& g = m_grab[h];
        if (g.entry < 0 && r.triggerPressed && m_hover[h] >= 0 && m_grab[1 - h].entry != m_hover[h]) {
            Entry& e = *m_entries[m_hover[h]];
            haptic(h);
            if (placement(m_hover[h]).locked) continue;  // a locked widget only buzzes
            Placement& p = placementRef(e);
            if (m_hoverPart[h] == kReset) {
                p.widthM = std::clamp(e.info.defaultWidthM, kMinWidthM, kMaxWidthM);
                fitSize(e, p);
                changed();
                continue;
            }
            g.entry = m_hover[h];
            g.distance = length(r.point - r.origin);
            g.offset = e.world.position - r.point;
            g.corner = m_hoverPart[h] >= kCorner0 && m_hoverPart[h] < kCorner0 + 4 ? m_hoverPart[h] - kCorner0 : -1;
            g.startWidth = p.widthM;
            g.startX = (r.panelU - 0.5f) * e.widthM;
            g.startY = (0.5f - r.panelV) * e.heightM;
        }
        if (g.entry < 0) continue;
        if (g.entry >= count || !r.tracked) {
            g = {};
            continue;
        }
        Entry& e = *m_entries[g.entry];
        Placement& p = placementRef(e);
        if (g.corner >= 0) {
            // Resizing around the center: the grabbed corner follows the hand along the diagonal.
            float t, u, v;
            const float len2 = g.startX * g.startX + g.startY * g.startY;
            if (len2 > 1e-8f && rayQuad(r.origin, r.dir, e.world, e.widthM, e.heightM, t, u, v)) {
                const float x = (u - 0.5f) * e.widthM, y = (0.5f - v) * e.heightM;
                const float scale = (x * g.startX + y * g.startY) / len2;
                p.widthM = std::clamp(g.startWidth * scale, kMinWidthM, kMaxWidthM);
                fitSize(e, p);
            }
            if (r.triggerReleased || !r.pressed) {
                g = {};
                haptic(h);
                changed();
            }
            continue;
        }
        // Stick: up / down = size, left / right = distance (right pushes it away).
        const float sx = std::fabs(input.JoyStick[h].x) > 0.25f ? input.JoyStick[h].x : 0.0f;
        const float sy = std::fabs(input.JoyStick[h].y) > 0.25f ? input.JoyStick[h].y : 0.0f;
        p.widthM = std::clamp(p.widthM * std::exp(sy * dt * 1.2f), kMinWidthM, kMaxWidthM);
        g.distance = std::clamp(g.distance * std::exp(sx * dt * 1.2f), kMinDistanceM, kMaxDistanceM);
        Pose world;
        world.position = r.origin + r.dir * g.distance + g.offset;
        world.orientation = facing(world.position, head.position);
        p.pose = compose(inverse(p.anchor == Anchor::Head ? head : m_anchor), world);
        p.placed = true;
        e.world = world;
        fitSize(e, p);
        if (r.triggerReleased || !r.pressed) {
            g = {};
            haptic(h);
            changed();
        }
    }
}

void WidgetHost::outlines(std::vector<Ribbon>& out) const {
    if (!m_arranging) return;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& e = *m_entries[i];
        if (e.fade <= 0.01f) continue;
        const int idx = static_cast<int>(i);
        const bool grabbed = m_grab[0].entry == idx || m_grab[1].entry == idx;
        const bool hover = m_hover[0] == idx || m_hover[1] == idx;
        const bool locked = placement(i).locked;
        Color c{1, 1, 1, 0.28f};
        if (locked) c = {1.0f, 0.75f, 0.4f, 0.45f};
        if (hover) c.a = 0.75f;
        if (grabbed) c = {0.45f, 0.75f, 1.0f, 0.95f};
        c.a *= e.fade;
        // Corner brackets rather than a full frame: lighter, and they don't cut through the content. They are the
        // resize handles too: the one pointed at (or dragged) lights up.
        const float w = e.widthM * 0.5f + 0.004f, h = e.heightM * 0.5f + 0.004f;
        const float arm = cornerSize(e);
        const Vec3 corners[4] = {{-w, h, 0}, {w, h, 0}, {-w, -h, 0}, {w, -h, 0}};  // corner 0..3
        for (int k = 0; k < 4; ++k) {
            const Vec3& at = corners[k];
            bool active = false;
            for (int hand = 0; hand < 2; ++hand) {
                if (m_grab[hand].entry == idx && m_grab[hand].corner == k) active = true;
                if (m_grab[hand].entry < 0 && m_hover[hand] == idx && m_hoverPart[hand] == kCorner0 + k) active = true;
            }
            const Color cc = active && !locked ? Color{0.45f, 0.75f, 1.0f, 0.95f * e.fade} : c;
            const float sx = at.x < 0 ? 1.0f : -1.0f, sy = at.y < 0 ? 1.0f : -1.0f;
            const Vec3 a = compose(e.world, Pose{{}, at}).position;
            const Vec3 bx = compose(e.world, Pose{{}, {at.x + sx * arm, at.y, 0}}).position;
            const Vec3 by = compose(e.world, Pose{{}, {at.x, at.y + sy * arm, 0}}).position;
            const float width = active ? 0.0045f : grabbed || hover ? 0.003f : 0.002f;
            out.push_back({a, bx, width, cc, {cc.r, cc.g, cc.b, cc.a * 0.2f}});
            out.push_back({a, by, width, cc, {cc.r, cc.g, cc.b, cc.a * 0.2f}});
        }
    }
}

// ---- Widgets sheet ---------------------------------------------------------------------------------------

std::vector<size_t> WidgetHost::visibleEntries() const {
    std::vector<size_t> out;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (pluginEnabled(m_entries[i]->pluginId)) out.push_back(i);
    }
    return out;
}

void WidgetHost::changed() {
    if (m_saveAt < 0) m_saveAt = m_now + 1.0;
}

void WidgetHost::setEnabled(size_t i, bool on) {
    placementRef(*m_entries[i]).enabled = on;
    LOG("widgets: %s %s", m_entries[i]->key.c_str(), on ? "on" : "off");
    changed();
}

void WidgetHost::setAnchor(size_t i, Anchor anchor) {
    Entry& e = *m_entries[i];
    Placement& p = placementRef(e);
    if (p.anchor == anchor) return;
    // Keep it where it is now, just expressed relative to the new anchor (the head from the last frame).
    if (p.placed && e.fade > 0) {
        p.pose = compose(inverse(anchor == Anchor::Head ? m_head : m_anchor), e.world);
    } else {
        p.placed = false;
    }
    p.anchor = anchor;
    changed();
}

void WidgetHost::setOpacity(size_t i, int index) {
    placementRef(*m_entries[i]).opacity = std::clamp(index, 0, kOpacityCount - 1);
    changed();
}

void WidgetHost::setLocked(size_t i, bool locked) {
    placementRef(*m_entries[i]).locked = locked;
    changed();
}

void WidgetHost::setOption(size_t i, size_t option, int choice) {
    const Entry& e = *m_entries[i];
    if (option >= e.info.options.size()) return;
    placementRef(e).options[e.info.options[option].key] = choice;
    changed();
}

void WidgetHost::resetPlacement(size_t i) {
    Placement& p = placementRef(*m_entries[i]);
    p.placed = false;
    changed();
}

void WidgetHost::setStyle(Style style) {
    m_preset.style = style;
    changed();
}

void WidgetHost::setGazeDim(bool on) {
    m_preset.gazeDim = on;
    changed();
}

void WidgetHost::linkGame(const std::wstring& exe, bool link) {
    if (exe.empty()) return;
    // One preset per game: unlink it from the others first.
    if (link) {
        for (const auto& name : m_presetNames) {
            if (name == m_preset.name) continue;
            const std::wstring path = m_presetDir + L"\\" + presetFileName(name);
            Preset p;
            if (presetFromJson(readTextFile(path), p) && lower(p.game) == lower(exe)) {
                p.game.clear();
                writeTextFile(path, presetToJson(p));
            }
        }
    }
    m_preset.game = link ? lower(exe) : L"";
    m_lastGame = lower(exe);  // don't switch away right after linking
    changed();
}

void WidgetHost::loadPresetList() {
    m_presetNames.clear();
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((m_presetDir + L"\\*.json").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        Preset p;
        if (!presetFromJson(readTextFile(m_presetDir + L"\\" + fd.cFileName), p)) continue;
        std::wstring name = p.name;
        if (name.empty()) {
            name = fd.cFileName;
            name.resize(name.size() - 5);
        }
        m_presetNames.push_back(name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(m_presetNames.begin(), m_presetNames.end(),
              [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
}

bool WidgetHost::loadPreset(const std::wstring& name) {
    if (name.empty()) return false;
    Preset p;
    if (!presetFromJson(readTextFile(m_presetDir + L"\\" + presetFileName(name)), p)) return false;
    if (p.name.empty()) p.name = name;
    m_preset = std::move(p);
    for (auto& g : m_grab) g = {};
    for (auto& e : m_entries) e->drawnStyle = -1;
    return true;
}

void WidgetHost::savePreset() {
    if (m_preset.name.empty()) return;
    if (!writeTextFile(m_presetDir + L"\\" + presetFileName(m_preset.name), presetToJson(m_preset))) {
        LOG("widgets: couldn't save preset \"%ls\"", m_preset.name.c_str());
    }
}

void WidgetHost::saveState() {
    if (!writeTextFile(m_dir + L"\\widgets.json", stateToJson(m_state))) LOG("widgets: couldn't save widgets.json");
}

bool WidgetHost::activatePreset(const std::wstring& name) {
    if (name == m_preset.name) return true;
    if (m_saveAt >= 0) {
        m_saveAt = -1;
        savePreset();
    }
    if (!loadPreset(name)) return false;
    m_state.activePreset = m_preset.name;
    saveState();
    LOG("widgets: preset \"%ls\"", m_preset.name.c_str());
    return true;
}

std::wstring WidgetHost::createPreset(const std::wstring& rawName) {
    std::wstring name = rawName;
    while (!name.empty() && iswspace(name.back())) name.pop_back();
    while (!name.empty() && iswspace(name.front())) name.erase(name.begin());
    if (name.empty()) return L"Type a name first.";
    if (name.size() > 40) return L"That's too long (40 characters at most).";
    for (const auto& n : m_presetNames) {
        if (_wcsicmp(n.c_str(), name.c_str()) == 0 || presetFileName(n) == presetFileName(name)) {
            return L"There's already a preset called that.";
        }
    }
    if (m_saveAt >= 0) {
        m_saveAt = -1;
        savePreset();
    }
    m_preset.name = name;
    m_preset.game.clear();  // the original keeps its game
    savePreset();
    loadPresetList();
    m_state.activePreset = name;
    saveState();
    LOG("widgets: new preset \"%ls\"", name.c_str());
    return {};
}

bool WidgetHost::deletePreset(const std::wstring& name) {
    if (m_presetNames.size() <= 1) return false;  // always keep one
    if (!DeleteFileW((m_presetDir + L"\\" + presetFileName(name)).c_str())) return false;
    LOG("widgets: deleted preset \"%ls\"", name.c_str());
    loadPresetList();
    if (name == m_preset.name) {
        m_saveAt = -1;
        m_preset.name.clear();
        if (!m_presetNames.empty()) activatePreset(m_presetNames.front());
    }
    return true;
}

// ---- Plugins ---------------------------------------------------------------------------------------------

bool WidgetHost::pluginEnabled(const std::string& id) const {
    const auto it = m_state.pluginsEnabled.find(id);
    if (it != m_state.pluginsEnabled.end()) return it->second;
    return id == kBuiltinPluginId;  // ours is on by default, imported ones are off until switched on
}

void WidgetHost::setPluginEnabled(const std::string& id, bool on) {
    m_state.pluginsEnabled[id] = on;
    saveState();
    if (id != kBuiltinPluginId) m_plugins.setEnabled(id, on);
    LOG("widgets: plugin %s %s", id.c_str(), on ? "on" : "off");
}

std::vector<PluginRow> WidgetHost::pluginRows() const {
    std::vector<PluginRow> out;
    PluginRow ours;
    ours.id = kBuiltinPluginId;
    ours.name = L"Sim racing";
    ours.detail = L"Built in · Le Mans Ultimate";
    ours.description = L"Delta, lap times, relative, standings, fuel, tyres, inputs, gear and radar";
    ours.builtin = true;
    ours.enabled = pluginEnabled(ours.id);
    ours.running = ours.enabled;
    ours.status = ours.enabled ? L"On" : L"Off";
    out.push_back(ours);
    for (const auto& m : m_plugins.plugins()) {
        PluginRow r;
        r.id = m.id;
        r.name = m.name;
        r.detail = m.version.empty() ? L"" : L"v" + m.version;
        if (!m.author.empty()) r.detail += (r.detail.empty() ? L"" : L" · ") + m.author;
        r.description = m.description;
        r.enabled = pluginEnabled(m.id);
        const auto status = m_plugins.status(m.id);
        r.running = status == PluginHost::Status::Running;
        r.failed = status == PluginHost::Status::Failed || status == PluginHost::Status::Crashed;
        r.status = m_plugins.statusText(m.id);
        out.push_back(r);
    }
    return out;
}

void WidgetHost::rescanPlugins() {
    m_plugins.scan(m_pluginDir);
    for (const auto& m : m_plugins.plugins()) {
        if (pluginEnabled(m.id)) m_plugins.setEnabled(m.id, true);
    }
    rebuildEntries();
}

std::wstring WidgetHost::installPlugin(const std::wstring& source, bool& ok) {
    std::wstring error;
    const std::string id = m_plugins.install(source, m_pluginDir, error);
    ok = !id.empty();
    if (!ok) return error;
    // A reinstalled plugin keeps its on / off; a new one starts off.
    if (!m_state.pluginsEnabled.count(id)) {
        m_state.pluginsEnabled[id] = false;
        saveState();
    }
    rescanPlugins();
    const PluginManifest* m = m_plugins.find(id);
    return L"Installed " + (m ? m->name : fromUtf8(id)) + L". Switch it on in the list to start it.";
}

std::wstring WidgetHost::removePlugin(const std::string& id, bool& ok) {
    std::wstring error;
    ok = m_plugins.remove(id, error);
    if (!ok) return error;
    m_state.pluginsEnabled.erase(id);
    saveState();
    rebuildEntries();
    return L"Removed.";
}

}  // namespace pd::widgets
