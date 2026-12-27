#pragma once

// Shows widgets in VR: the built-in racing and System widgets and the ones external plugins draw. Owns each
// plugin's active preset (which of its widgets are on, where they are, how they look, its settings), the
// plugin processes and the sim reader.
//
// Widgets show while the overlay itself is hidden (racing ones only while driving). While the Plugins sheet is
// open ("arranging") the enabled widgets show, those of the plugin whose page is open only (racing ones with
// demo data if no sim is running), and can be grabbed. While arranging, the trigger grabs a widget; while
// it's held the stick changes its size (up / down) and distance (left / right); it keeps facing you,
// and turning the wrist tilts it (see rollgrab.h). Grabbing
// one of its corners instead resizes it (the corner follows the hand), and a resized widget shows a "Reset
// size" button at its top. In-place widgets stay where they are put relative to the recentered pose (head yaw
// and position when Home was last held, or when the headset was put on), so holding Home in a game brings
// them back in front with it. In-the-game widgets stay in the game's cockpit (gamepose.h) instead; head widgets
// follow the head like the FPS counter.

#include <d3d11.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "eyelayer.h"
#include "input.h"
#include "quadlayer.h"
#include "sim/simsource.h"
#include "uisurface.h"
#include "widgets/pluginhost.h"
#include "widgets/presets.h"
#include "widgets/rollgrab.h"
#include "widgets/widget.h"

namespace pd::widgets {

inline constexpr const char* kBuiltinPluginId = "builtin.simracing";
inline constexpr const char* kSystemPluginId = "builtin.system";
inline bool isBuiltinPlugin(const std::string& id) { return id == kBuiltinPluginId || id == kSystemPluginId; }
inline constexpr int kWidgetTargetBase = 100;  // PanelTarget ids of widgets while arranging

// One widget image to show this frame.
using WidgetLayer = pd::QuadLayer;

struct PluginRow {
    std::string id;
    std::wstring name, version, author, description, status, folder;
    bool builtin = false, enabled = false, failed = false, running = false;
    int widgets = 0, widgetsOn = 0;  // in its active preset
    bool hasSettings = false;
};


class WidgetHost {
public:
    WidgetHost();
    ~WidgetHost();

    // With a null session widgets draw only into their canvases (previews).
    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    struct Frame {
        double now = 0;
        float dt = 0;
        Pose head;
        bool headValid = false;
        bool overlayVisible = false;  // screens and toolbar shown (widgets hide then, except while arranging)
        bool arranging = false;       // Plugins sheet open
        std::string arrangePlugin;    // the plugin whose page is open: only its widgets show and can be grabbed
        std::wstring gameExe;         // lower-case exe name of the game in front, if any
        Pose anchor;                  // the recentered pose (head yaw and position when Home was last held)
        bool anchorValid = false;
        Pose gameAnchor;              // the cockpit of the game in front (`anchor` while there's none)
        const sys::Snapshot* system = nullptr;  // what the System widgets show
    };
    void update(const Frame& frame);

    // True while some widget is (or may soon be) on screen over a game: keeps the overlay composited.
    bool wantComposited() const;
    // Whether a System widget ("fps", "gpu"...) is switched on in the active preset (its data is worth sampling,
    // so it's there the moment the widget shows).
    bool systemWidgetEnabled(const char* id) const;
    void layers(std::vector<WidgetLayer>& out) const;

    // Arranging.
    void targets(std::vector<PanelTarget>& out) const;
    void handleArranging(const HandRay rays[2], const pvrInputState& input, const Pose& head, float dt,
                         const std::function<void(int)>& haptic);
    void outlines(std::vector<Ribbon>& out) const;
    bool grabbing() const { return m_grab[0].entry >= 0 || m_grab[1].entry >= 0; }

    // ---- The Plugins sheet ----
    struct Entry;
    // A plugin's widgets, in display order (indices for the calls below).
    std::vector<size_t> entriesOf(const std::string& pluginId) const;
    size_t count() const { return m_entries.size(); }
    const Entry& entry(size_t i) const { return *m_entries[i]; }
    const WidgetInfo& info(size_t i) const { return m_entries[i]->info; }
    std::wstring pluginName(size_t i) const { return m_entries[i]->pluginName; }
    const Placement& placement(size_t i) const;
    void setEnabled(size_t i, bool on);
    void setAnchor(size_t i, Anchor anchor);
    // In place or in the game, for all of a plugin's widgets but the ones that follow the head.
    void setAllAnchors(const std::string& pluginId, Anchor anchor);
    void setOpacity(size_t i, int index);
    void setLocked(size_t i, bool locked);
    void setOption(size_t i, size_t option, int choice);
    // A theme of its own for one widget, or none: the plugin's.
    void setWidgetStyle(size_t i, std::optional<Style> style);
    void resetPlacement(size_t i);
    int find(const std::string& key) const;

    // Each plugin's presets.
    const Preset& preset(const std::string& pluginId) const;
    std::vector<std::wstring> presetNames(const std::string& pluginId) const;
    void setStyle(const std::string& pluginId, Style style);
    void setTransparent(const std::string& pluginId, bool on);
    void setGazeDim(const std::string& pluginId, bool on);
    // Links the plugin's active preset to the game in front (or unlinks it); a game has one preset per plugin.
    void linkGame(const std::string& pluginId, const std::wstring& exe, bool link);
    bool activatePreset(const std::string& pluginId, const std::wstring& name);
    // Copies the active preset under a new name and switches to it. Returns an error text, or empty.
    std::wstring createPreset(const std::string& pluginId, const std::wstring& name);
    bool deletePreset(const std::string& pluginId, const std::wstring& name);

    // A plugin's own settings (external plugins declare them in plugin.json), saved in its preset.
    const std::vector<OptionDef>& settingsOf(const std::string& pluginId) const;
    int setting(const std::string& pluginId, size_t index) const;
    void setSetting(const std::string& pluginId, size_t index, int choice);

    // What the user can bind keys and buttons to on the plugin's page. The overlay reads them and keeps the bindings.
    const std::vector<ShortcutDef>& shortcutsOf(const std::string& pluginId) const;
    std::vector<std::string> pluginIds() const;  // built-in first, then the installed ones
    std::wstring pluginTitle(const std::string& pluginId) const;
    // An external plugin's shortcut was pressed: pass it on.
    void shortcutPressed(const std::string& pluginId, size_t index) { m_plugins.shortcutPressed(pluginId, index); }

    // Thumbnails: a widget as its plugin's preset shows it, or a sample of the plugin's widgets in a theme.
    Thumbnail widgetThumbnail(size_t i) const;
    Thumbnail themeThumbnail(const std::string& pluginId, Style style, bool transparent) const;
    // One widget in a theme, on the background its plugin's preset has.
    Thumbnail widgetThemeThumbnail(size_t i, Style style) const;
    // Draws a thumbnail into `canvas` (of the thumbnail's size), between the caller's BeginDraw and EndDraw.
    void paintThumbnail(const std::string& key, Canvas& canvas);

    std::vector<PluginRow> pluginRows() const;
    void setPluginEnabled(const std::string& id, bool on);
    bool pluginEnabled(const std::string& id) const;
    void rescanPlugins();
    // Returns a message for the user and whether it worked.
    std::wstring installPlugin(const std::wstring& source, bool& ok);
    std::wstring removePlugin(const std::string& id, bool& ok);

    struct Entry {
        std::string key;  // "plugin/widget", the key in presets
        std::string pluginId;
        std::wstring pluginName;
        WidgetInfo info;
        Widget* builtin = nullptr;
        int width = 0, height = 0;  // canvas pixels now (a built-in widget's size can follow its options)

        std::unique_ptr<UiSurface> surface;
        bool surfaceFailed = false;
        bool hasImage = false;
        bool wanted = false;
        float fade = 0;  // 0 hidden .. 1 shown
        float gaze = 1;  // dimmed when not looked at
        float drawnOpacity = -1;
        int drawnStyle = -1;
        int drawnOverlay = -1;  // the arranging marks drawn over it
        std::vector<int> drawnOptions;
        uint64_t drawnVersion = ~0ull;
        double nextDraw = 0;
        // External plugin frames.
        uint32_t frameSeq = 0;
        std::vector<uint8_t> pixels;
        bool haveFrame = false, newFrame = false;
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        // Where it is this frame.
        Pose world;
        float widthM = 0, heightM = 0;
        bool headLocked = false;
    };

private:
    // A plugin's presets: the active one and the names of all of them.
    struct Presets {
        Preset preset;
        std::vector<std::wstring> names;
        double saveAt = -1;
    };
    struct Grab {
        int entry = -1;
        float distance = 0;  // along the ray
        Vec3 offset;         // grab point -> widget center, world
        int corner = -1;     // resizing from this corner (0 top left, 1 top right, 2 bottom left, 3 bottom right)
        float startWidth = 0;
        RollGrab roll;       // tilting it with the wrist
        float startX = 0, startY = 0;  // the grab point from the center, meters in the widget's plane
    };
    // What a hand points at on a widget while arranging.
    enum Part { kBody = 0, kCorner0 = 1, kReset = 5 };

    void rebuildEntries();
    Presets& presetsOf(const std::string& pluginId);
    const Presets* findPresets(const std::string& pluginId) const;
    Placement& placementRef(const Entry& e);
    std::vector<int> optionsFor(const Entry& e, const Placement& p) const;
    void canvasSizeFor(const Entry& e, const std::vector<int>& options, Style style, int& width, int& height) const;
    // The widget a theme is shown with: the first one switched on, else the first.
    int sampleEntry(const std::string& pluginId) const;
    Thumbnail themedThumbnail(size_t i, Style style, bool transparent) const;
    void placeDefault(Entry& e, Placement& p);
    const Pose& anchorPose(Anchor anchor) const;  // what placements with this anchor are relative to
    void draw(Entry& e, const Placement& p, const DrawContext& ctx, float opacity, bool arranging, int overlay);
    void fitSize(Entry& e, const Placement& p) const;   // meters from the placement and the canvas size
    float cornerSize(const Entry& e) const;               // meters
    bool sizeChanged(const Placement& p, const Entry& e) const;
    D2D1_RECT_F resetRect(const Entry& e) const;          // canvas pixels
    int partAt(size_t i, float u, float v) const;
    int overlayState(size_t i, const Placement& p) const;
    void drawOverlay(Canvas& cv, const Entry& e, int state) const;
    std::wstring presetDir(const std::string& pluginId) const;
    void loadPresetList(const std::string& pluginId, Presets& p);
    bool loadPreset(const std::string& pluginId, Presets& p, const std::wstring& name);
    void ensurePresets();          // every plugin has an active preset (a default one the first time)
    void migrateLegacyPresets();   // presets from before each plugin had its own
    Preset defaultPreset(const std::string& pluginId) const;
    void savePreset(const std::string& pluginId);
    void writeSettingsFile(const std::string& pluginId);  // for an external plugin: its preset's values
    void saveState();
    void changed(const std::string& pluginId);  // the plugin's preset changed: save soon

    pvrSessionHandle m_session = nullptr;
    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    std::wstring m_dir, m_presetDir, m_pluginDir, m_settingsDir;

    std::vector<std::unique_ptr<Widget>> m_builtins;        // Le Mans Ultimate
    std::vector<std::unique_ptr<Widget>> m_systemBuiltins;  // System
    std::vector<std::unique_ptr<Entry>> m_entries;
    PluginHost m_plugins;
    sim::SimSource m_sim;
    sim::Snapshot m_demo;
    sim::Derived m_demoDerived;

    std::map<std::string, Presets> m_presets;  // plugin id ->
    WidgetState m_state;
    double m_now = 0;
    Pose m_head;
    Pose m_anchor;      // in-place widgets are placed relative to it
    Pose m_gameAnchor;  // and in-the-game ones to this
    std::wstring m_lastGame;
    bool m_arranging = false;
    std::string m_arrangePlugin;
    bool m_composited = false;
    sys::Snapshot m_demoSystem;  // thumbnails
    sim::Snapshot m_thumbSim;
    sim::Derived m_thumbDerived;

    Grab m_grab[2];
    int m_hover[2] = {-1, -1};
    int m_hoverPart[2] = {kBody, kBody};
};

}  // namespace pd::widgets
