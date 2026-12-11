#pragma once

// The "Widgets" sheet above the toolbar. While it's open the screens step aside and every enabled widget
// shows (with demo data when no sim runs), so they can be grabbed and arranged. Three tabs:
//   Widgets: the widgets of the enabled plugins, on / off; a widget's page has its anchor, opacity, lock
//            and options
//   Presets: look (style, gaze dimming), the game the preset is for, switching / new / delete
//   Plugins: built-in and imported plugins, on / off / remove, importing from Downloads
// The overlay owns all values; this class lays out, hit tests and draws (like SettingsPanel).

#include <string>
#include <vector>

#include "uisurface.h"

namespace pd {

enum class WidgetsControl {
    None,
    TabWidgets,
    TabPresets,
    TabPlugins,
    Close,
    Back,
    WidgetToggle,  // index = row
    WidgetOpen,    // index = row
    Anchor,        // index = choice
    Opacity,       // index = choice
    Locked,
    Option,        // index = option * 16 + choice
    ResetPlace,
    Style,         // index = choice
    GazeDim,
    GameLink,
    PresetItem,    // index = row
    PresetDelete,  // index = row
    PresetNew,
    Confirm,
    Cancel,
    NameCreate,
    NameCancel,
    PluginToggle,  // index = row
    PluginRemove,  // index = row
    Import,
    Rescan,
    ImportItem,    // index = row
};

struct WidgetsHit {
    WidgetsControl control = WidgetsControl::None;
    int index = -1;
    bool operator==(const WidgetsHit&) const = default;
};

enum class WidgetsTab { Widgets, Presets, Plugins };
enum class WidgetsView { List, Widget, NewPreset, Import };

class WidgetsPanel {
public:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 1000;

    struct Row {
        std::wstring name, detail;
        bool on = false;
        bool operator==(const Row&) const = default;
    };
    struct Option {
        std::wstring label;
        std::vector<std::wstring> choices;
        int selected = 0;
        bool operator==(const Option&) const = default;
    };
    struct PluginItem {
        std::wstring name, detail, status;
        bool on = false, removable = false, failed = false, running = false;
        bool operator==(const PluginItem&) const = default;
    };

    struct State {
        WidgetsTab tab = WidgetsTab::Widgets;
        WidgetsView view = WidgetsView::List;
        WidgetsHit hover, pressed;
        float scroll = 0;  // pixels, of whichever list is shown
        // Widgets
        std::vector<Row> widgets;
        // A widget's page
        std::wstring widgetName, widgetDescription;
        int anchor = 0, opacity = 0;
        bool locked = false;
        std::vector<Option> options;
        // Presets
        int style = 0;
        bool gazeDim = false;
        std::wstring gameName;  // in front now ("" = none)
        bool gameLinked = false;
        std::wstring linkedGame;  // the game this preset is for, if not the one in front
        std::vector<std::wstring> presets;
        int activePreset = -1;
        int deletePreset = -1;  // waiting for "delete"
        std::wstring newName;
        bool caret = true;
        std::wstring newNameNote;
        bool newNameError = false;
        // Plugins
        std::vector<PluginItem> plugins;
        int removePlugin = -1;  // waiting for "remove"
        std::vector<std::wstring> imports;
        std::wstring message;
        bool messageError = false;
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    WidgetsHit hitTest(float u, float v, const State& state) const;
    // How far the shown list scrolls (pixels).
    static float maxScroll(const State& state);

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);
    void drawWidgets(const State& s);
    void drawWidget(const State& s);
    void drawPresets(const State& s);
    void drawNewPreset(const State& s);
    void drawPlugins(const State& s);
    void drawImport(const State& s);
    void drawTab(const D2D1_RECT_F& r, WidgetsControl control, const wchar_t* label, bool active, const State& s);
    void drawButton(const D2D1_RECT_F& r, WidgetsControl control, const wchar_t* icon, const std::wstring& label,
                    bool on, const State& s, int index = -1, bool enabled = true);
    void drawSwitch(const D2D1_RECT_F& r, bool on, bool enabled);
    void drawToggleRow(float y, WidgetsControl control, const wchar_t* label, bool on, const State& s,
                       const std::wstring& note = L"", bool enabled = true);
    void drawChoice(float y, WidgetsControl control, const std::wstring& label, const std::vector<std::wstring>& choices,
                    int selected, const State& s, int indexBase = 0);
    void drawText(const std::wstring& text, const D2D1_RECT_F& r, IDWriteTextFormat* format, const D2D1_COLOR_F& color);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_tabFormat, m_labelFormat, m_buttonFormat, m_noteFormat, m_iconFormat,
        m_listFormat, m_detailFormat, m_headFormat, m_paraFormat, m_choiceFormat, m_fieldFormat, m_closeIconFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
