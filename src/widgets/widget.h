#pragma once

// A widget: a small panel shown in VR over games (delta, relative, tyres...). Widgets only draw; where they
// are, whether they're on, locked or faded is the WidgetHost's business, the same for built-in widgets and
// the ones external plugins send as images (see docs/plugins.md).

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sim/simdata.h"
#include "system/sysdata.h"
#include "widgets/canvas.h"

namespace pd::widgets {

// A choice the user can make for a widget (shown as a row of buttons in the Widgets sheet).
struct OptionDef {
    std::string key;                    // saved in presets
    std::wstring label;
    std::vector<std::wstring> choices;
    int defaultIndex = 0;
};

struct WidgetInfo {
    std::string id;                     // unique within its plugin, saved in presets
    std::wstring name;
    std::wstring description;
    int width = 400, height = 200;      // canvas pixels (a built-in widget may use another size per options)
    float defaultWidthM = 0.25f;        // size in VR of `width` pixels
    // Default spot relative to the viewer (recentered pose): meters right, up, forward (+ = in front).
    float defaultRight = 0, defaultUp = -0.25f, defaultForward = 0.8f;
    bool needsSim = true;               // only shown while driving (or while arranging widgets); else whenever the
                                        // overlay is hidden, in a game or not
    float updateHz = 10;                // how often it redraws while its data changes
    std::vector<OptionDef> options;
    bool animated = false;              // redraws at updateHz even when no new data came (moves between samples)
};

// Something a plugin does at the press of a key or button. The user picks the input on the plugin's page; the overlay
// reads it together with its own shortcuts and passes the press on.
struct ShortcutDef {
    std::string id;            // unique within its plugin
    std::wstring name;
    std::wstring description;  // when to set it and what it does
};
inline constexpr size_t kMaxPluginShortcuts = 6;  // PVRBO_MAX_SHORTCUTS

struct DrawContext {
    const sim::Snapshot& snapshot;
    const sim::Derived& derived;
    const std::vector<int>& options;    // chosen index per OptionDef, same order
    double now = 0;
    const sys::Snapshot* system = nullptr;  // System widgets' data (always set for them)
    int option(size_t i) const { return i < options.size() ? options[i] : 0; }
};

// A picture of a widget for the Plugins sheet: what to draw (a key for WidgetHost::paintThumbnail), at which
// canvas size; `version` changes when it would look different.
struct Thumbnail {
    std::string key;
    int width = 0, height = 0;
    uint64_t version = 0;
    bool operator==(const Thumbnail&) const = default;
};

// The default choice for every option of a widget.
inline std::vector<int> defaultOptions(const WidgetInfo& info) {
    std::vector<int> out;
    for (const auto& o : info.options) out.push_back(o.defaultIndex);
    return out;
}

class Widget {
public:
    virtual ~Widget() = default;
    virtual const WidgetInfo& info() const = 0;
    // Draws one frame between Canvas::begin and Canvas::end (the host calls those).
    virtual void draw(Canvas& canvas, const DrawContext& ctx) = 0;
    // The canvas size for these options and theme; the same pixels-per-meter as info().width at the chosen width.
    virtual void canvasSize(const std::vector<int>& options, Style style, int& width, int& height) const {
        (void)options;
        (void)style;
        width = info().width;
        height = info().height;
    }
};

// The racing widgets that come with the overlay ("Le Mans Ultimate" plugin).
std::vector<std::unique_ptr<Widget>> makeRacingWidgets();
// What they can be told with a key or button (WidgetHost::shortcutsOf; the overlay does it).
inline constexpr const char* kGameRecenterShortcut = "game_recenter";
const std::vector<ShortcutDef>& racingShortcuts();
// The PC and headset widgets that come with the overlay ("System" plugin).
std::vector<std::unique_ptr<Widget>> makeSystemWidgets();

}  // namespace pd::widgets
