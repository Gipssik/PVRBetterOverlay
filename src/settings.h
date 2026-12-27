#pragma once

#include <array>
#include <map>
#include <string>

#include "audio.h"
#include "inputcode.h"
#include "layout.h"

namespace pd {

// What a shortcut (Settings > Shortcuts) does. The order is the order of the rows.
enum class Shortcut {
    ToggleOverlay,
    Recenter,
    HandsFree,
    Widgets,
    PinnedWindows,
    Passthrough,
    Theater,
    Screenshot,
    Record,
    Count
};
constexpr size_t kShortcutCount = static_cast<size_t>(Shortcut::Count);
const wchar_t* shortcutLabel(Shortcut s);

// Persisted in %LOCALAPPDATA%\PVRBetterOverlay\settings.ini. Missing keys fall back to these defaults.
struct Settings {
    LayoutParams layout;
    float theaterWidthM = 3.2f;     // theater mode: primary screen only, bigger and farther away
    float theaterDistanceM = 2.4f;
    // Audio defaults from before PVRBetterOverlay first changed them, for "Restore previous" (empty = nothing to restore).
    AudioDefaults audioRestore;
    bool srgb = true;              // declare desktop pixels as sRGB to the compositor
    bool environment = true;       // draw our environment behind the screens when no game is running
    std::wstring background;       // the user's own picture instead of the scenery (a file in this folder; empty = none)
    bool backgroundOn = true;      // show it (off: the scenery, keeping the picture for later)
    std::wstring clock = L"auto";  // the toolbar's clock: 12, 24, or auto = as Windows shows the time
    float pointerPitchDeg = 0.0f;  // tilt the laser relative to the controller's forward axis
    float pointerSmoothing = 0.5f; // 0 = raw, closer to 1 = steadier but laggier cursor
    std::wstring controllerType = L"auto";  // auto, or crystal / index / vive if the runtime's answer is wrong
    bool updateCheck = true;       // check GitHub for new releases in the background
    std::wstring updateSkipped;    // release version the user chose to skip ("Skip this version")
    // Shortcuts: a keyboard key and an alternative (key, wheel or gamepad button) for each; none by default.
    std::array<std::array<InputCode, 2>, kShortcutCount> shortcuts{};
    // Plugins' shortcuts (set on the plugin's page), by "<plugin id>/<shortcut id>": the same two columns.
    std::map<std::string, std::array<InputCode, 2>> pluginShortcuts;
    bool handsFree = false;        // gaze points, the headset's volume buttons click (Settings > Overlay)
    bool swipeTyping = false;      // draw words across the virtual keyboard; a letter then types on release
    bool screensToView = false;    // each time the overlay shows, the screens come to where you look
    // Recording and screenshot settings are Pimax Play's own (capturesettings.h), not kept here.
    // Whether the "PVRBetterOverlay Repair" task (run as SYSTEM) links the overlay back in after a Pimax Play
    // update restores Pimax's own. The task reads this key itself (scripts\repair.ps1): keep its name.
    bool autoRepair = true;

    static Settings load(const std::wstring& path);
    void save(const std::wstring& path) const;
};

}  // namespace pd
