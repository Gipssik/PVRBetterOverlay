#pragma once

// Shows widgets in VR: the built-in racing widgets and the ones external plugins draw. Owns the active preset
// (which widgets are on, where they are, how they look), the plugin processes and the sim reader.
//
// Widgets show over games while the overlay itself is hidden, and all of them while the Widgets sheet is
// open ("arranging"), with demo data if no sim is running. While arranging, the trigger grabs a widget; while
// it's held the stick changes its size (up / down) and distance (left / right); it keeps facing you. Grabbing
// one of its corners instead resizes it (the corner follows the hand), and a resized widget shows a "Reset
// size" button at its top. Cockpit widgets stay where they are put relative to the recentered pose (head yaw
// and position when Home was last held, or when the headset was put on), so holding Home in a game brings
// them back in front with it; head widgets follow the head like the FPS counter.

#include <d3d11.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "eyelayer.h"
#include "input.h"
#include "sim/simsource.h"
#include "uisurface.h"
#include "widgets/pluginhost.h"
#include "widgets/presets.h"
#include "widgets/widget.h"

namespace pd::widgets {

inline constexpr const char* kBuiltinPluginId = "builtin.simracing";
inline constexpr int kWidgetTargetBase = 100;  // PanelTarget ids of widgets while arranging

// One widget image to show this frame.
struct WidgetLayer {
    pvrTextureSwapChain chain = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    int width = 0, height = 0;
    Pose pose;       // relative to the head when headLocked, else world
    Pose worldPose;  // world, always (for drawing it into an eye buffer instead)
    float widthM = 0, heightM = 0;
    bool headLocked = false;
};

struct PluginRow {
    std::string id;
    std::wstring name, detail, description, status;
    bool builtin = false, enabled = false, failed = false, running = false;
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
        bool arranging = false;       // Widgets sheet open
        std::wstring gameExe;         // lower-case exe name of the game in front, if any
        Pose anchor;                  // the recentered pose (head yaw and position when Home was last held)
        bool anchorValid = false;
    };
    void update(const Frame& frame);

    // True while some widget is (or may soon be) on screen over a game: keeps the overlay composited.
    bool wantComposited() const;
    void layers(std::vector<WidgetLayer>& out) const;

    // Arranging.
    void targets(std::vector<PanelTarget>& out) const;
    void handleArranging(const HandRay rays[2], const pvrInputState& input, const Pose& head, float dt,
                         const std::function<void(int)>& haptic);
    void outlines(std::vector<Ribbon>& out) const;
    bool grabbing() const { return m_grab[0].entry >= 0 || m_grab[1].entry >= 0; }

    // ---- The Widgets sheet ----
    struct Entry;
    // Widgets of the enabled plugins, in display order (indices for the calls below).
    std::vector<size_t> visibleEntries() const;
    size_t count() const { return m_entries.size(); }
    const Entry& entry(size_t i) const { return *m_entries[i]; }
    const WidgetInfo& info(size_t i) const { return m_entries[i]->info; }
    std::wstring pluginName(size_t i) const { return m_entries[i]->pluginName; }
    const Placement& placement(size_t i) const;
    void setEnabled(size_t i, bool on);
    void setAnchor(size_t i, Anchor anchor);
    void setOpacity(size_t i, int index);
    void setLocked(size_t i, bool locked);
    void setOption(size_t i, size_t option, int choice);
    void resetPlacement(size_t i);
    int find(const std::string& key) const;

    const Preset& preset() const { return m_preset; }
    const std::vector<std::wstring>& presetNames() const { return m_presetNames; }
    void setStyle(Style style);
    void setGazeDim(bool on);
    // Links the active preset to the game in front (or unlinks it); a game has one preset.
    void linkGame(const std::wstring& exe, bool link);
    bool activatePreset(const std::wstring& name);
    // Copies the active preset under a new name and switches to it. Returns an error text, or empty.
    std::wstring createPreset(const std::wstring& name);
    bool deletePreset(const std::wstring& name);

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
    struct Grab {
        int entry = -1;
        float distance = 0;  // along the ray
        Vec3 offset;         // grab point -> widget center, world
        int corner = -1;     // resizing from this corner (0 top left, 1 top right, 2 bottom left, 3 bottom right)
        float startWidth = 0;
        float startX = 0, startY = 0;  // the grab point from the center, meters in the widget's plane
    };
    // What a hand points at on a widget while arranging.
    enum Part { kBody = 0, kCorner0 = 1, kReset = 5 };

    void rebuildEntries();
    Placement& placementRef(const Entry& e);
    std::vector<int> optionsFor(const Entry& e, const Placement& p) const;
    void placeDefault(Entry& e, Placement& p);
    void draw(Entry& e, const Placement& p, const DrawContext& ctx, float opacity, bool arranging, int overlay);
    void fitSize(Entry& e, const Placement& p) const;   // meters from the placement and the canvas size
    float cornerSize(const Entry& e) const;               // meters
    bool sizeChanged(const Placement& p, const Entry& e) const;
    D2D1_RECT_F resetRect(const Entry& e) const;          // canvas pixels
    int partAt(size_t i, float u, float v) const;
    int overlayState(size_t i, const Placement& p) const;
    void drawOverlay(Canvas& cv, const Entry& e, int state) const;
    void loadPresetList();
    bool loadPreset(const std::wstring& name);
    void savePreset();
    void saveState();
    void changed();  // the preset changed: save soon

    pvrSessionHandle m_session = nullptr;
    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    std::wstring m_dir, m_presetDir, m_pluginDir;

    std::vector<std::unique_ptr<Widget>> m_builtins;
    std::vector<std::unique_ptr<Entry>> m_entries;
    PluginHost m_plugins;
    sim::SimSource m_sim;
    sim::Snapshot m_demo;
    sim::Derived m_demoDerived;

    Preset m_preset;
    std::vector<std::wstring> m_presetNames;
    WidgetState m_state;
    double m_saveAt = -1;
    double m_now = 0;
    Pose m_head;
    Pose m_anchor;  // cockpit widgets are placed relative to it
    std::wstring m_lastGame;
    bool m_arranging = false;
    bool m_composited = false;

    Grab m_grab[2];
    int m_hover[2] = {-1, -1};
    int m_hoverPart[2] = {kBody, kBody};
};

}  // namespace pd::widgets
