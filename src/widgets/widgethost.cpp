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
    m_settingsDir = m_dir + L"\\settings";
    m_pluginDir = appDataDir() + L"\\plugins";
    CreateDirectoryW(m_dir.c_str(), nullptr);
    CreateDirectoryW(m_presetDir.c_str(), nullptr);
    CreateDirectoryW(m_settingsDir.c_str(), nullptr);

    m_builtins = makeRacingWidgets();
    m_systemBuiltins = makeSystemWidgets();
    stateFromJson(readTextFile(m_dir + L"\\widgets.json"), m_state);
    m_plugins.setSettingsDir(m_settingsDir);
    m_plugins.scan(m_pluginDir);
    rebuildEntries();
    migrateLegacyPresets();
    ensurePresets();
    for (const auto& m : m_plugins.plugins()) {
        writeSettingsFile(m.id);  // before it starts, so it's there to read
        if (pluginEnabled(m.id)) m_plugins.setEnabled(m.id, true);
    }
    for (const auto& [id, p] : m_presets) {
        LOG("widgets: %s: preset \"%ls\" of %zu", id.c_str(), p.preset.name.c_str(), p.names.size());
    }
    LOG("widgets: %zu widgets", m_entries.size());
    return true;
}

void WidgetHost::shutdown() {
    for (auto& [id, p] : m_presets) {
        if (p.saveAt >= 0) savePreset(id);
        p.saveAt = -1;
    }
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
    for (const auto& w : m_builtins) add(kBuiltinPluginId, L"Le Mans Ultimate", w->info(), w.get());
    for (const auto& w : m_systemBuiltins) add(kSystemPluginId, L"System", w->info(), w.get());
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

std::vector<std::string> WidgetHost::pluginIds() const {
    std::vector<std::string> out{kBuiltinPluginId, kSystemPluginId};
    for (const auto& m : m_plugins.plugins()) out.push_back(m.id);
    return out;
}

WidgetHost::Presets& WidgetHost::presetsOf(const std::string& pluginId) { return m_presets[pluginId]; }

const WidgetHost::Presets* WidgetHost::findPresets(const std::string& pluginId) const {
    const auto it = m_presets.find(pluginId);
    return it == m_presets.end() ? nullptr : &it->second;
}

Placement& WidgetHost::placementRef(const Entry& e) { return presetsOf(e.pluginId).preset.widgets[e.info.id]; }

const Placement& WidgetHost::placement(size_t i) const {
    static const Placement kNone;
    const Entry& e = *m_entries[i];
    const Presets* p = findPresets(e.pluginId);
    if (!p) return kNone;
    const auto it = p->preset.widgets.find(e.info.id);
    return it == p->preset.widgets.end() ? kNone : it->second;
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

void WidgetHost::canvasSizeFor(const Entry& e, const std::vector<int>& options, Style style, int& width, int& height) const {
    width = e.info.width;
    height = e.info.height;
    if (e.builtin) e.builtin->canvasSize(options, style, width, height);
    width = std::clamp(width, 16, 4096);
    height = std::clamp(height, 16, 4096);
}

void WidgetHost::placeDefault(Entry& e, Placement& p) {
    // The same spot relative to the head (head widgets) or to the recentered pose (in-place widgets): in front,
    // facing you.
    const Vec3 local{e.info.defaultRight, e.info.defaultUp, -e.info.defaultForward};
    if (p.widthM <= 0) p.widthM = std::clamp(e.info.defaultWidthM, kMinWidthM, kMaxWidthM);
    p.pose.position = local;
    p.pose.orientation = facing(local, {0, 0, 0});
    p.placed = true;
    changed(e.pluginId);
}

const Pose& WidgetHost::anchorPose(Anchor anchor) const {
    return anchor == Anchor::Head ? m_head : anchor == Anchor::Game ? m_gameAnchor : m_anchor;
}

// ---- Per frame -------------------------------------------------------------------------------------------

void WidgetHost::update(const Frame& f) {
    m_now = f.now;
    m_head = f.head;
    if (f.anchorValid) {
        m_anchor = f.anchor;
        m_gameAnchor = f.gameAnchor;
    }
    m_arranging = f.arranging;
    m_arrangePlugin = f.arranging ? f.arrangePlugin : std::string();
    m_plugins.tick(f.now);

    // Each plugin's preset linked to the game that just came to the front.
    if (f.gameExe != m_lastGame) {
        m_lastGame = f.gameExe;
        for (const std::string& id : pluginIds()) {
            const Presets& ps = presetsOf(id);
            if (f.gameExe.empty() || f.arranging || lower(ps.preset.game) == f.gameExe) continue;
            const std::vector<std::wstring> names = ps.names;
            for (const auto& name : names) {
                Preset p;
                if (presetFromJson(readTextFile(presetDir(id) + L"\\" + presetFileName(name)), p) && lower(p.game) == f.gameExe) {
                    LOG("widgets: %ls is in front, %s switches to preset \"%ls\"", f.gameExe.c_str(), id.c_str(), name.c_str());
                    activatePreset(id, name);
                    break;
                }
            }
        }
    }

    // The sim reader runs while a racing widget is on.
    bool wantSim = false;
    if (pluginEnabled(kBuiltinPluginId)) {
        for (size_t i = 0; i < m_entries.size(); ++i) {
            if (m_entries[i]->builtin && m_entries[i]->pluginId == kBuiltinPluginId && placement(i).enabled) wantSim = true;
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
    const uint64_t simVersion = demo ? static_cast<uint64_t>(f.now * 1000) : pub->snapshot.version;
    static const sys::Snapshot kNoSystem;
    const sys::Snapshot& system = f.system ? *f.system : kNoSystem;

    const Vec3 forward = rotate(f.head.orientation, {0, 0, -1});
    bool composited = false;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        Entry& e = *m_entries[i];
        const bool pluginOn = pluginEnabled(e.pluginId);
        const Preset& preset = presetsOf(e.pluginId).preset;
        const auto it = preset.widgets.find(e.info.id);
        const bool enabled = pluginOn && it != preset.widgets.end() && it->second.enabled;
        const bool hasData = !e.info.needsSim || driving;
        const bool arrangingThis = f.arranging && (m_arrangePlugin.empty() || e.pluginId == m_arrangePlugin);
        e.wanted = enabled && f.headValid && (f.arranging ? arrangingThis : !f.overlayVisible && hasData);
        if (enabled && !f.overlayVisible && (hasData || !e.info.needsSim)) composited = true;
        if (pluginOn && !e.builtin) {
            uint32_t flags = 0;
            if (e.wanted) flags |= PVRBO_SHOWN;
            if (f.arranging && e.pluginId == m_arrangePlugin) flags |= PVRBO_EDITING;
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

        // How big: the canvas can follow the options and the theme (a built-in widget's variants).
        const auto options = optionsFor(e, p);
        int cw = 0, ch = 0;
        const Style widgetStyle = preset.styleOf(p);
        canvasSizeFor(e, options, widgetStyle, cw, ch);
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
        e.world = compose(anchorPose(p.anchor), p.pose);

        // Gaze dimming: full while looked at, fading to kGazeDimmed further out.
        float gazeTarget = 1;
        if (preset.gazeDim && !f.arranging) {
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
        const int style = static_cast<int>(widgetStyle) * 2 + (preset.transparent ? 1 : 0);
        const int overlay = f.arranging ? overlayState(i, p) : -1;
        bool redraw = !e.hasImage || std::fabs(opacity - e.drawnOpacity) > 0.001f || style != e.drawnStyle ||
                      options != e.drawnOptions || e.newFrame || overlay != e.drawnOverlay;
        const uint64_t version = e.pluginId == kSystemPluginId ? system.version : simVersion;
        if (e.builtin && (version != e.drawnVersion || e.info.animated) && f.now >= e.nextDraw) redraw = true;
        if (!e.builtin && !e.haveFrame && f.arranging != (e.drawnVersion == 1)) redraw = true;  // placeholder
        if (!redraw) continue;
        const DrawContext ctx{snap, derived, options, f.now, &system};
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

    for (auto& [id, ps] : m_presets) {
        if (ps.saveAt >= 0 && f.now >= ps.saveAt && !grabbing()) {
            ps.saveAt = -1;
            savePreset(id);
        }
    }
}

void WidgetHost::draw(Entry& e, const Placement& p, const DrawContext& ctx, float opacity, bool arranging, int overlay) {
    Canvas cv(*e.surface);
    const Preset& preset = presetsOf(e.pluginId).preset;
    if (e.builtin) {
        cv.begin(preset.styleOf(p), preset.transparent, opacity);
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
    cv.begin(preset.styleOf(p), preset.transparent, arranging ? opacity : 0.0f);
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

bool WidgetHost::systemWidgetEnabled(const char* id) const {
    const int i = find(std::string(kSystemPluginId) + "/" + id);
    return i >= 0 && pluginEnabled(kSystemPluginId) && placement(static_cast<size_t>(i)).enabled;
}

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
            const Presets* ps = findPresets(e->pluginId);
            Pose pose;
            if (ps) {
                const auto it = ps->preset.widgets.find(e->info.id);
                if (it != ps->preset.widgets.end()) pose = it->second.pose;
            }
            l.pose = pose;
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
    if (!m_arranging || m_arrangePlugin.empty()) return;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& e = *m_entries[i];
        if (!e.wanted || e.fade < 0.5f || e.pluginId != m_arrangePlugin) continue;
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
                changed(e.pluginId);
                continue;
            }
            g.entry = m_hover[h];
            g.distance = length(r.point - r.origin);
            g.offset = e.world.position - r.point;
            g.corner = m_hoverPart[h] >= kCorner0 && m_hoverPart[h] < kCorner0 + 4 ? m_hoverPart[h] - kCorner0 : -1;
            g.startWidth = p.widthM;
            g.roll.begin(tiltOf(facing(e.world.position, head.position), e.world.orientation));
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
                changed(e.pluginId);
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
        float handTilt = 0;
        bool snapped = false;
        // Not with the gaze: nobody holds their head level while looking around.
        const bool tiltValid = !r.gaze && tiltAround(r.hand.orientation, r.dir, handTilt);
        const float tilt = g.roll.update(tiltValid, handTilt, snapped);
        if (snapped) haptic(h);
        world.orientation = facing(world.position, head.position) * quatFromAxisAngle({0, 0, 1}, tilt);
        p.pose = compose(inverse(p.anchor == Anchor::Head ? head : anchorPose(p.anchor)), world);
        p.placed = true;
        e.world = world;
        fitSize(e, p);
        if (r.triggerReleased || !r.pressed) {
            g = {};
            haptic(h);
            changed(e.pluginId);
        }
    }
}

void WidgetHost::outlines(std::vector<Ribbon>& out) const {
    if (!m_arranging || m_arrangePlugin.empty()) return;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const Entry& e = *m_entries[i];
        if (e.fade <= 0.01f || e.pluginId != m_arrangePlugin) continue;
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

// ---- Plugins sheet ---------------------------------------------------------------------------------------

std::vector<size_t> WidgetHost::entriesOf(const std::string& pluginId) const {
    std::vector<size_t> out;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i]->pluginId == pluginId) out.push_back(i);
    }
    return out;
}

void WidgetHost::changed(const std::string& pluginId) {
    Presets& p = presetsOf(pluginId);
    if (p.saveAt < 0) p.saveAt = m_now + 1.0;
}

void WidgetHost::setEnabled(size_t i, bool on) {
    placementRef(*m_entries[i]).enabled = on;
    LOG("widgets: %s %s", m_entries[i]->key.c_str(), on ? "on" : "off");
    changed(m_entries[i]->pluginId);
}

void WidgetHost::setAnchor(size_t i, Anchor anchor) {
    Entry& e = *m_entries[i];
    Placement& p = placementRef(e);
    if (p.anchor == anchor) return;
    // Keep it where it is now, just expressed relative to the new anchor (the head from the last frame).
    // In place <-> in the game works for a hidden widget too: neither depends on where the head is now.
    if (p.placed && (e.fade > 0 || (p.anchor != Anchor::Head && anchor != Anchor::Head))) {
        p.pose = compose(inverse(anchorPose(anchor)), compose(anchorPose(p.anchor), p.pose));
    } else {
        p.placed = false;
    }
    p.anchor = anchor;
    changed(e.pluginId);
}

void WidgetHost::setAllAnchors(const std::string& pluginId, Anchor anchor) {
    for (const size_t i : entriesOf(pluginId)) {
        if (placement(i).anchor != Anchor::Head) setAnchor(i, anchor);
    }
}

void WidgetHost::setOpacity(size_t i, int index) {
    placementRef(*m_entries[i]).opacity = std::clamp(index, 0, kOpacityCount - 1);
    changed(m_entries[i]->pluginId);
}

void WidgetHost::setLocked(size_t i, bool locked) {
    placementRef(*m_entries[i]).locked = locked;
    changed(m_entries[i]->pluginId);
}

void WidgetHost::setOption(size_t i, size_t option, int choice) {
    const Entry& e = *m_entries[i];
    if (option >= e.info.options.size()) return;
    placementRef(e).options[e.info.options[option].key] = choice;
    changed(e.pluginId);
}

void WidgetHost::setWidgetStyle(size_t i, std::optional<Style> style) {
    placementRef(*m_entries[i]).style = style;
    changed(m_entries[i]->pluginId);
}

void WidgetHost::resetPlacement(size_t i) {
    Placement& p = placementRef(*m_entries[i]);
    p.placed = false;
    changed(m_entries[i]->pluginId);
}

const Preset& WidgetHost::preset(const std::string& pluginId) const {
    static const Preset kNone;
    const Presets* p = findPresets(pluginId);
    return p ? p->preset : kNone;
}

std::vector<std::wstring> WidgetHost::presetNames(const std::string& pluginId) const {
    const Presets* p = findPresets(pluginId);
    return p ? p->names : std::vector<std::wstring>{};
}

void WidgetHost::setStyle(const std::string& pluginId, Style style) {
    presetsOf(pluginId).preset.style = style;
    changed(pluginId);
}

void WidgetHost::setTransparent(const std::string& pluginId, bool on) {
    presetsOf(pluginId).preset.transparent = on;
    changed(pluginId);
}

void WidgetHost::setGazeDim(const std::string& pluginId, bool on) {
    presetsOf(pluginId).preset.gazeDim = on;
    changed(pluginId);
}

void WidgetHost::linkGame(const std::string& pluginId, const std::wstring& exe, bool link) {
    if (exe.empty()) return;
    Presets& ps = presetsOf(pluginId);
    // One preset per game and plugin: unlink it from the plugin's others first.
    if (link) {
        for (const auto& name : ps.names) {
            if (name == ps.preset.name) continue;
            const std::wstring path = presetDir(pluginId) + L"\\" + presetFileName(name);
            Preset p;
            if (presetFromJson(readTextFile(path), p) && lower(p.game) == lower(exe)) {
                p.game.clear();
                writeTextFile(path, presetToJson(p));
            }
        }
    }
    ps.preset.game = link ? lower(exe) : L"";
    m_lastGame = lower(exe);  // don't switch away right after linking
    changed(pluginId);
}

std::wstring WidgetHost::presetDir(const std::string& pluginId) const { return m_presetDir + L"\\" + fromUtf8(pluginId); }

void WidgetHost::loadPresetList(const std::string& pluginId, Presets& ps) {
    ps.names.clear();
    const std::wstring dir = presetDir(pluginId);
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*.json").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        Preset p;
        if (!presetFromJson(readTextFile(dir + L"\\" + fd.cFileName), p)) continue;
        std::wstring name = p.name;
        if (name.empty()) {
            name = fd.cFileName;
            name.resize(name.size() - 5);
        }
        ps.names.push_back(name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(ps.names.begin(), ps.names.end(),
              [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
}

bool WidgetHost::loadPreset(const std::string& pluginId, Presets& ps, const std::wstring& name) {
    if (name.empty()) return false;
    Preset p;
    if (!presetFromJson(readTextFile(presetDir(pluginId) + L"\\" + presetFileName(name)), p)) return false;
    if (p.name.empty()) p.name = name;
    ps.preset = std::move(p);
    for (auto& g : m_grab) g = {};
    for (auto& e : m_entries) {
        if (e->pluginId == pluginId) e->drawnStyle = -1;
    }
    return true;
}

Preset WidgetHost::defaultPreset(const std::string& pluginId) const {
    Preset p;
    p.name = L"Default";
    // A few widgets everyone racing wants. They only show while driving.
    if (pluginId == kBuiltinPluginId) {
        for (const char* id : {"delta", "relative", "gear", "radar"}) p.widgets[id].enabled = true;
    }
    return p;
}

void WidgetHost::ensurePresets() {
    for (const std::string& id : pluginIds()) {
        Presets& ps = presetsOf(id);
        if (!ps.preset.name.empty()) continue;
        CreateDirectoryW(presetDir(id).c_str(), nullptr);
        loadPresetList(id, ps);
        if (ps.names.empty()) {
            ps.preset = defaultPreset(id);
            savePreset(id);
            loadPresetList(id, ps);
            m_state.activePresets[id] = ps.preset.name;
            saveState();
            continue;
        }
        const auto it = m_state.activePresets.find(id);
        if ((it == m_state.activePresets.end() || !loadPreset(id, ps, it->second)) && !loadPreset(id, ps, ps.names.front())) {
            ps.preset = {};
            ps.preset.name = ps.names.front();
        }
    }
}

void WidgetHost::migrateLegacyPresets() {
    // Presets straight in widgets\presets are from before each plugin had its own: split them by plugin, keep
    // the originals in presets\v1.
    std::vector<std::wstring> files;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((m_presetDir + L"\\*.json").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (files.empty()) return;
    const std::wstring backup = m_presetDir + L"\\v1";
    CreateDirectoryW(backup.c_str(), nullptr);
    for (const auto& file : files) {
        const std::wstring path = m_presetDir + L"\\" + file;
        Preset old;
        if (presetFromJson(readTextFile(path), old)) {
            if (old.name.empty()) old.name = file.substr(0, file.size() - 5);
            for (auto& [pluginId, p] : splitLegacyPreset(old)) {
                CreateDirectoryW(presetDir(pluginId).c_str(), nullptr);
                const std::wstring to = presetDir(pluginId) + L"\\" + presetFileName(p.name);
                if (GetFileAttributesW(to.c_str()) == INVALID_FILE_ATTRIBUTES) writeTextFile(to, presetToJson(p));
                if (old.name == m_state.legacyActivePreset) m_state.activePresets[pluginId] = p.name;
                LOG("widgets: preset \"%ls\" -> %s", p.name.c_str(), pluginId.c_str());
            }
        }
        MoveFileExW(path.c_str(), (backup + L"\\" + file).c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    saveState();
}

void WidgetHost::savePreset(const std::string& pluginId) {
    const Presets* ps = findPresets(pluginId);
    if (!ps || ps->preset.name.empty()) return;
    CreateDirectoryW(presetDir(pluginId).c_str(), nullptr);
    if (!writeTextFile(presetDir(pluginId) + L"\\" + presetFileName(ps->preset.name), presetToJson(ps->preset))) {
        LOG("widgets: couldn't save preset \"%ls\" of %s", ps->preset.name.c_str(), pluginId.c_str());
    }
    writeSettingsFile(pluginId);
}

void WidgetHost::writeSettingsFile(const std::string& pluginId) {
    const PluginManifest* m = m_plugins.find(pluginId);
    const Presets* ps = findPresets(pluginId);
    if (!m || !ps) return;
    if (!writeTextFile(m_plugins.settingsFile(pluginId), pluginSettingsJson(pluginId, ps->preset, m->settings, m->widgets))) {
        LOG("widgets: couldn't write the settings of %s", pluginId.c_str());
        return;
    }
    m_plugins.settingsChanged(pluginId);
}

void WidgetHost::saveState() {
    if (!writeTextFile(m_dir + L"\\widgets.json", stateToJson(m_state))) LOG("widgets: couldn't save widgets.json");
}

bool WidgetHost::activatePreset(const std::string& pluginId, const std::wstring& name) {
    Presets& ps = presetsOf(pluginId);
    if (name == ps.preset.name) return true;
    if (ps.saveAt >= 0) {
        ps.saveAt = -1;
        savePreset(pluginId);
    }
    if (!loadPreset(pluginId, ps, name)) return false;
    m_state.activePresets[pluginId] = ps.preset.name;
    saveState();
    writeSettingsFile(pluginId);
    LOG("widgets: %s: preset \"%ls\"", pluginId.c_str(), ps.preset.name.c_str());
    return true;
}

std::wstring WidgetHost::createPreset(const std::string& pluginId, const std::wstring& rawName) {
    Presets& ps = presetsOf(pluginId);
    std::wstring name = rawName;
    while (!name.empty() && iswspace(name.back())) name.pop_back();
    while (!name.empty() && iswspace(name.front())) name.erase(name.begin());
    if (name.empty()) return L"Type a name first.";
    if (name.size() > 40) return L"That's too long (40 characters at most).";
    for (const auto& n : ps.names) {
        if (_wcsicmp(n.c_str(), name.c_str()) == 0 || presetFileName(n) == presetFileName(name)) {
            return L"There's already a preset called that.";
        }
    }
    if (ps.saveAt >= 0) {
        ps.saveAt = -1;
        savePreset(pluginId);
    }
    ps.preset.name = name;
    ps.preset.game.clear();  // the original keeps its game
    savePreset(pluginId);
    loadPresetList(pluginId, ps);
    m_state.activePresets[pluginId] = name;
    saveState();
    LOG("widgets: %s: new preset \"%ls\"", pluginId.c_str(), name.c_str());
    return {};
}

bool WidgetHost::deletePreset(const std::string& pluginId, const std::wstring& name) {
    Presets& ps = presetsOf(pluginId);
    if (ps.names.size() <= 1) return false;  // always keep one
    if (!DeleteFileW((presetDir(pluginId) + L"\\" + presetFileName(name)).c_str())) return false;
    LOG("widgets: %s: deleted preset \"%ls\"", pluginId.c_str(), name.c_str());
    loadPresetList(pluginId, ps);
    if (name == ps.preset.name) {
        ps.saveAt = -1;
        ps.preset.name.clear();
        if (!ps.names.empty()) activatePreset(pluginId, ps.names.front());
    }
    return true;
}

const std::vector<OptionDef>& WidgetHost::settingsOf(const std::string& pluginId) const {
    static const std::vector<OptionDef> kNone;
    const PluginManifest* m = m_plugins.find(pluginId);
    return m ? m->settings : kNone;
}

const std::vector<ShortcutDef>& WidgetHost::shortcutsOf(const std::string& pluginId) const {
    static const std::vector<ShortcutDef> kNone;
    if (pluginId == kBuiltinPluginId) return racingShortcuts();
    const PluginManifest* m = m_plugins.find(pluginId);
    return m ? m->shortcuts : kNone;
}

std::wstring WidgetHost::pluginTitle(const std::string& pluginId) const {
    for (const auto& row : pluginRows()) {
        if (row.id == pluginId) return row.name;
    }
    return fromUtf8(pluginId);
}

int WidgetHost::setting(const std::string& pluginId, size_t index) const {
    const auto& defs = settingsOf(pluginId);
    if (index >= defs.size()) return 0;
    const auto& values = preset(pluginId).settings;
    const auto it = values.find(defs[index].key);
    return it != values.end() && it->second >= 0 && it->second < static_cast<int>(defs[index].choices.size())
               ? it->second
               : defs[index].defaultIndex;
}

void WidgetHost::setSetting(const std::string& pluginId, size_t index, int choice) {
    const auto& defs = settingsOf(pluginId);
    if (index >= defs.size()) return;
    presetsOf(pluginId).preset.settings[defs[index].key] = std::clamp(choice, 0, static_cast<int>(defs[index].choices.size()) - 1);
    changed(pluginId);
}

// ---- Thumbnails ------------------------------------------------------------------------------------------

namespace {
uint64_t mixHash(uint64_t h, uint64_t v) { return (h ^ (v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2))) * 0x100000001b3ull; }
}  // namespace

int WidgetHost::sampleEntry(const std::string& pluginId) const {
    int first = -1;
    for (const size_t i : entriesOf(pluginId)) {
        if (first < 0) first = static_cast<int>(i);
        if (placement(i).enabled) return static_cast<int>(i);
    }
    return first;
}

Thumbnail WidgetHost::widgetThumbnail(size_t i) const {
    const Entry& e = *m_entries[i];
    const Preset& p = preset(e.pluginId);
    const auto options = optionsFor(e, placement(i));
    Thumbnail t;
    t.key = "w:" + e.key;
    const Style style = p.styleOf(placement(i));
    canvasSizeFor(e, options, style, t.width, t.height);
    uint64_t h = mixHash(static_cast<uint64_t>(style), p.transparent ? 1 : 0);
    for (const int o : options) h = mixHash(h, static_cast<uint64_t>(o));
    // An external plugin's latest frame, now and then.
    if (!e.builtin) h = mixHash(h, e.haveFrame ? 1 + static_cast<uint64_t>(m_now / 2) : 0);
    t.version = h;
    return t;
}

Thumbnail WidgetHost::themeThumbnail(const std::string& pluginId, Style style, bool transparent) const {
    const int i = sampleEntry(pluginId);
    return i < 0 ? Thumbnail{} : themedThumbnail(static_cast<size_t>(i), style, transparent);
}

Thumbnail WidgetHost::widgetThemeThumbnail(size_t i, Style style) const {
    return themedThumbnail(i, style, preset(m_entries[i]->pluginId).transparent);
}

Thumbnail WidgetHost::themedThumbnail(size_t i, Style style, bool transparent) const {
    Thumbnail t;
    const Entry& e = *m_entries[i];
    const auto options = optionsFor(e, placement(i));
    t.key = "t:" + std::to_string(static_cast<int>(style)) + (transparent ? ":1:" : ":0:") + e.key;
    canvasSizeFor(e, options, style, t.width, t.height);
    uint64_t h = mixHash(static_cast<uint64_t>(style), transparent ? 1 : 0);
    for (const int o : options) h = mixHash(h, static_cast<uint64_t>(o));
    t.version = mixHash(h, static_cast<uint64_t>(i));
    return t;
}

void WidgetHost::paintThumbnail(const std::string& key, Canvas& cv) {
    // "w:<plugin/widget>" as its preset shows it, "t:<style>:<transparent>:<plugin/widget>" in a theme.
    std::string widgetKey;
    Style style = Style::Standard;
    bool transparent = false;
    bool themed = false;
    if (key.rfind("w:", 0) == 0) {
        widgetKey = key.substr(2);
    } else if (key.rfind("t:", 0) == 0 && key.size() > 6) {
        style = static_cast<Style>(std::clamp(key[2] - '0', 0, kStyleCount - 1));
        transparent = key[4] == '1';
        widgetKey = key.substr(6);
        themed = true;
    }
    const int i = find(widgetKey);
    if (i < 0) return;
    Entry& e = *m_entries[i];
    if (!themed) {
        style = preset(e.pluginId).styleOf(placement(i));
        transparent = preset(e.pluginId).transparent;
    }
    const auto options = optionsFor(e, placement(i));
    if (e.builtin) {
        // Demo data from a fixed moment, so it doesn't change between draws.
        if (m_demoSystem.version == 0) {
            sys::makeDemo(100.0, m_demoSystem);
            m_demoSystem.version = 1;
            sim::makeDemo(100.0, m_thumbSim, m_thumbDerived);
        }
        cv.begin(style, transparent, 1.0f);
        const DrawContext ctx{m_thumbSim, m_thumbDerived, options, 100.0, &m_demoSystem};
        e.builtin->draw(cv, ctx);
        cv.end();
        return;
    }
    cv.begin(style, transparent, 1.0f);
    const float w = cv.width(), h = cv.height();
    if (e.haveFrame && e.pixels.size() >= static_cast<size_t>(e.info.width) * e.info.height * 4) {
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                                   D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (SUCCEEDED(cv.d2d()->CreateBitmap({static_cast<UINT32>(e.info.width), static_cast<UINT32>(e.info.height)},
                                             e.pixels.data(), static_cast<UINT32>(e.info.width) * 4, &props, bitmap.put()))) {
            cv.d2d()->DrawBitmap(bitmap.get(), {0, 0, w, h}, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
        }
    } else {
        cv.plate({0, 0, w, h});
        const float size = std::clamp(h * 0.16f, 16.0f, 40.0f);
        cv.text(e.info.name, {24, h * 0.5f - size * 1.3f, w - 24, h * 0.5f}, size, colors::kText, Align::Center);
        cv.text(L"No picture until it shows", {24, h * 0.5f, w - 24, h * 0.5f + size * 1.2f}, size * 0.7f, colors::kDim,
                Align::Center);
    }
    cv.end();
}

// ---- Plugins ---------------------------------------------------------------------------------------------

bool WidgetHost::pluginEnabled(const std::string& id) const {
    const auto it = m_state.pluginsEnabled.find(id);
    if (it != m_state.pluginsEnabled.end()) return it->second;
    return isBuiltinPlugin(id);  // ours are on by default, imported ones are off until switched on
}

void WidgetHost::setPluginEnabled(const std::string& id, bool on) {
    m_state.pluginsEnabled[id] = on;
    saveState();
    if (!isBuiltinPlugin(id)) m_plugins.setEnabled(id, on);
    LOG("widgets: plugin %s %s", id.c_str(), on ? "on" : "off");
}

std::vector<PluginRow> WidgetHost::pluginRows() const {
    std::vector<PluginRow> out;
    auto counts = [&](PluginRow& r) {
        for (const size_t i : entriesOf(r.id)) {
            ++r.widgets;
            if (placement(i).enabled) ++r.widgetsOn;
        }
        r.hasSettings = !settingsOf(r.id).empty();
    };
    PluginRow ours;
    ours.id = kBuiltinPluginId;
    ours.name = L"Le Mans Ultimate";
    ours.author = L"Built in";
    ours.description = L"Delta, lap times, relative, standings, fuel and energy, tyres, inputs, gear and revs, a proximity "
                       L"radar and damage, from the game's telemetry. They show while you're on track.";
    ours.builtin = true;
    ours.enabled = pluginEnabled(ours.id);
    ours.running = ours.enabled;
    ours.status = ours.enabled ? L"On" : L"Off";
    counts(ours);
    out.push_back(ours);
    PluginRow system;
    system.id = kSystemPluginId;
    system.name = L"System";
    system.author = L"Built in";
    system.description = L"Frame rate and frame time, stability, the headset's settings, GPU, CPU, memory, a clock and the "
                         L"session time. They show whenever the screens are hidden, in a game or not.";
    system.builtin = true;
    system.enabled = pluginEnabled(system.id);
    system.running = system.enabled;
    system.status = system.enabled ? L"On" : L"Off";
    counts(system);
    out.push_back(system);
    for (const auto& m : m_plugins.plugins()) {
        PluginRow r;
        r.id = m.id;
        r.name = m.name;
        r.version = m.version;
        r.author = m.author;
        r.description = m.description;
        r.folder = m.folder;
        r.enabled = pluginEnabled(m.id);
        const auto status = m_plugins.status(m.id);
        r.running = status == PluginHost::Status::Running;
        r.failed = status == PluginHost::Status::Failed || status == PluginHost::Status::Crashed;
        r.status = m_plugins.statusText(m.id);
        counts(r);
        out.push_back(r);
    }
    return out;
}

void WidgetHost::rescanPlugins() {
    m_plugins.scan(m_pluginDir);
    rebuildEntries();
    ensurePresets();
    for (const auto& m : m_plugins.plugins()) {
        writeSettingsFile(m.id);
        if (pluginEnabled(m.id)) m_plugins.setEnabled(m.id, true);
    }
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
    return L"Installed " + (m ? m->name : fromUtf8(id)) + L". Switch it on to start it.";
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
