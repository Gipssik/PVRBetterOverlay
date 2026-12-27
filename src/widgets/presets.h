#pragma once

// Widget presets: each plugin has its own. A preset says which of the plugin's widgets are on, where they are,
// how they look (theme) and the plugin's settings. Saved as JSON, one file per preset in
// %LOCALAPPDATA%\PVRBetterOverlay\widgets\presets\<plugin id>, plus widgets\widgets.json for each plugin's
// active preset and which plugins are on. The format is documented in docs/plugins.md.

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "vrmath.h"
#include "widgets/canvas.h"
#include "widgets/widget.h"

namespace pd::widgets {

enum class Anchor {
    World,  // stays where it was put, relative to the recentered pose
    Game,   // stays in the game's cockpit (gamepose.h), however you recenter; like World while no game is in front
    Head,   // follows the head, like the FPS counter
};

struct Placement {
    bool enabled = false;
    Anchor anchor = Anchor::World;
    bool placed = false;        // pose set (else the widget's default spot)
    Pose pose;                  // relative to the recentered pose (World), the cockpit (Game) or the head (Head)
    float widthM = 0;           // meters; 0 = the widget's default size
    int opacity = 0;            // index into kOpacities
    bool locked = false;        // can't be grabbed while arranging
    std::map<std::string, int> options;  // option key -> chosen index
    std::optional<Style> style;          // its own theme; none = the preset's
};

inline constexpr int kAnchorCount = 3;  // the choices' order in the sheet too
inline const wchar_t* anchorName(Anchor a) {
    return a == Anchor::Head ? L"With your head" : a == Anchor::Game ? L"In the game" : L"In place";
}

inline constexpr float kOpacities[] = {1.0f, 0.85f, 0.7f, 0.5f};
inline constexpr int kOpacityCount = 4;

struct Preset {
    std::wstring name;
    Style style = Style::Standard;
    bool transparent = false;   // the theme without its panels: content floats over the game
    bool gazeDim = false;       // fade widgets you aren't looking at
    std::wstring game;          // exe name (lower case) this preset switches on for; empty = none
    std::map<std::string, Placement> widgets;  // widget id -> placement
    std::map<std::string, int> settings;       // the plugin's setting key -> chosen index
    Style styleOf(const Placement& w) const { return w.style.value_or(style); }
};

std::string presetToJson(const Preset& preset);
bool presetFromJson(const std::string& json, Preset& preset);

// Presets from before plugins had their own held every plugin's widgets ("plugin/widget" keys): one preset per
// plugin found in it, with the same name, theme and game.
std::map<std::string, Preset> splitLegacyPreset(const Preset& preset);

// The file name for a preset name (no path separators or reserved characters).
std::wstring presetFileName(const std::wstring& name);

// widgets.json: each plugin's active preset and which plugins are switched on.
struct WidgetState {
    std::map<std::string, std::wstring> activePresets;  // plugin id -> preset name
    std::map<std::string, bool> pluginsEnabled;         // plugin id -> on (missing: its default)
    std::wstring legacyActivePreset;                    // from before per-plugin presets (read only)
};
std::string stateToJson(const WidgetState& state);
bool stateFromJson(const std::string& json, WidgetState& state);

// What an external plugin reads from PVRBO_SETTINGS_FILE: its active preset's theme, its settings and each
// widget's options (index and text of each choice).
std::string pluginSettingsJson(const std::string& pluginId, const Preset& preset, const std::vector<OptionDef>& settings,
                               const std::vector<WidgetInfo>& widgets);

std::string readTextFile(const std::wstring& path);
bool writeTextFile(const std::wstring& path, const std::string& text);  // via a temp file, then renamed
std::string toUtf8(const std::wstring& s);
std::wstring fromUtf8(const std::string& s);

}  // namespace pd::widgets
