#pragma once

// A widget: a small panel shown in VR over games (delta, relative, tyres...). Widgets only draw; where they
// are, whether they're on, locked or faded is the WidgetHost's business, the same for built-in widgets and
// the ones external plugins send as images (see docs/plugins.md).

#include <memory>
#include <string>
#include <vector>

#include "sim/simdata.h"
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
    bool needsSim = true;               // only shown while driving (or while arranging widgets)
    float updateHz = 10;                // how often it redraws while its data changes
    std::vector<OptionDef> options;
    bool animated = false;              // redraws at updateHz even when no new data came (moves between samples)
};

struct DrawContext {
    const sim::Snapshot& snapshot;
    const sim::Derived& derived;
    const std::vector<int>& options;    // chosen index per OptionDef, same order
    double now = 0;
    int option(size_t i) const { return i < options.size() ? options[i] : 0; }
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
    // The canvas size for these options; the same pixels-per-meter as info().width at the chosen width.
    virtual void canvasSize(const std::vector<int>& options, int& width, int& height) const {
        (void)options;
        width = info().width;
        height = info().height;
    }
};

// The racing widgets that come with the overlay ("Sim racing" plugin).
std::vector<std::unique_ptr<Widget>> makeRacingWidgets();

}  // namespace pd::widgets
