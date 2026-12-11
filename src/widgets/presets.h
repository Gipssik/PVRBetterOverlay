#pragma once

// Widget presets: which widgets are on, where they are, how they look. Saved as JSON, one file per preset in
// %LOCALAPPDATA%\PVRBetterOverlay\widgets\presets, plus widgets\widgets.json for the active preset and which
// plugins are on. The format is documented in docs/plugins.md.

#include <map>
#include <string>
#include <vector>

#include "vrmath.h"
#include "widgets/canvas.h"

namespace pd::widgets {

enum class Anchor {
    World,  // stays where it was put (in the cockpit), relative to the recentered seat position
    Head,   // follows the head, like the FPS counter
};

struct Placement {
    bool enabled = false;
    Anchor anchor = Anchor::World;
    bool placed = false;        // pose set (else the widget's default spot)
    Pose pose;                  // relative to the recentered pose (World) or the head (Head)
    float widthM = 0;           // meters; 0 = the widget's default size
    int opacity = 0;            // index into kOpacities
    bool locked = false;        // can't be grabbed while arranging
    std::map<std::string, int> options;  // option key -> chosen index
};

inline constexpr float kOpacities[] = {1.0f, 0.85f, 0.7f, 0.5f};
inline constexpr int kOpacityCount = 4;

struct Preset {
    std::wstring name;
    Style style = Style::Minimal;
    bool gazeDim = false;       // fade widgets you aren't looking at
    std::wstring game;          // exe name (lower case) this preset switches on for; empty = none
    std::map<std::string, Placement> widgets;  // "plugin/widget" -> placement
};

std::string presetToJson(const Preset& preset);
bool presetFromJson(const std::string& json, Preset& preset);

// The file name for a preset name (no path separators or reserved characters).
std::wstring presetFileName(const std::wstring& name);

// widgets.json: the active preset and which plugins are switched on.
struct WidgetState {
    std::wstring activePreset;
    std::map<std::string, bool> pluginsEnabled;  // plugin id -> on (missing: its default)
};
std::string stateToJson(const WidgetState& state);
bool stateFromJson(const std::string& json, WidgetState& state);

std::string readTextFile(const std::wstring& path);
bool writeTextFile(const std::wstring& path, const std::string& text);  // via a temp file, then renamed
std::string toUtf8(const std::wstring& s);
std::wstring fromUtf8(const std::string& s);

}  // namespace pd::widgets
