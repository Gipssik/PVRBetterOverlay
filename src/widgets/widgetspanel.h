#pragma once

// The "Plugins" sheet above the toolbar: the plugins as cards (on / off, open), and a plugin's own page with
// the tabs it has:
//   Widgets   its widgets as cards with a picture each, on / off; a widget's page has its anchor, opacity,
//             lock and options, and a theme of its own if it shouldn't follow the plugin's
//   Look      the theme (pictured with one of its widgets), panel or transparent, gaze dimming
//   Presets   the game the preset is for, switching / new / delete (each plugin has its own presets)
//   Settings  the plugin's own settings, if it declares any
//   About     what it is, version, folder, removing an installed plugin
// While a plugin's page is open the screens step aside and its enabled widgets show, to grab and arrange.
// The overlay owns all values; this class lays out, hit tests and draws (like SettingsPanel). Widget pictures
// are drawn by a painter the overlay sets, into bitmaps kept until they'd look different.

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "shortcutfield.h"
#include "uisurface.h"
#include "widgets/canvas.h"
#include "widgets/widget.h"

namespace pd {

enum class WidgetsControl {
    None,
    Close,
    Back,
    Import,
    Rescan,
    PluginOpen,    // index = card
    PluginToggle,  // index = card
    PluginSwitch,  // on a plugin's page
    Tab,           // index = WidgetsTab
    WidgetToggle,  // index = card
    WidgetOpen,    // index = card
    Anchor,        // index = choice
    Opacity,       // index = choice
    Locked,
    Option,        // index = option * 16 + choice
    WidgetStyle,   // index = 0 the plugin's theme, 1.. a theme of its own
    ResetPlace,
    Style,         // index = theme
    Background,    // index = 0 panel, 1 transparent
    GazeDim,
    AllAnchor,     // index = 0 in place, 1 in the game: every widget of the plugin not on your head
    GameLink,
    PresetItem,    // index = row
    PresetDelete,  // index = row
    PresetNew,
    Confirm,
    Cancel,
    NameCreate,
    NameCancel,
    Setting,       // index = setting * 16 + choice
    ShortcutField,  // index = row * 2 + column (0 keyboard, 1 alternative)
    ShortcutClear,
    Remove,
    ImportItem,    // index = row
};

struct WidgetsHit {
    WidgetsControl control = WidgetsControl::None;
    int index = -1;
    bool operator==(const WidgetsHit&) const = default;
};

enum class WidgetsTab { Widgets, Look, Presets, Settings, Shortcuts, About };
enum class WidgetsView { Plugins, Plugin, Widget, NewPreset, Import };
const wchar_t* widgetsTabName(WidgetsTab tab);

class WidgetsPanel {
public:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 1000;

    struct Option {
        std::wstring label;
        std::vector<std::wstring> choices;
        int selected = 0;
        bool operator==(const Option&) const = default;
    };
    struct PluginCard {
        std::wstring name, description, detail, status;  // detail: "Built in · 3 of 9 widgets on"
        bool on = false, failed = false, running = false;
        bool operator==(const PluginCard&) const = default;
    };
    struct WidgetCard {
        std::wstring name, detail;
        bool on = false;
        widgets::Thumbnail thumb;
        bool operator==(const WidgetCard&) const = default;
    };
    struct ThemeCard {
        std::wstring name, description;
        widgets::Thumbnail thumb;  // empty key: no picture (a plugin that draws itself)
        bool operator==(const ThemeCard&) const = default;
    };
    struct AboutRow {
        std::wstring label, value;
        bool operator==(const AboutRow&) const = default;
    };

    struct State {
        WidgetsView view = WidgetsView::Plugins;
        WidgetsTab tab = WidgetsTab::Widgets;
        WidgetsHit hover, pressed;
        float scroll = 0;  // pixels, of whichever list is shown
        std::wstring message;
        bool messageError = false;
        // The plugins
        std::vector<PluginCard> plugins;
        // A plugin's page
        std::wstring pluginName;
        bool pluginOn = false;
        std::vector<WidgetsTab> tabs;
        std::vector<WidgetCard> widgets;
        // A widget's page
        std::wstring widgetName, widgetDescription;
        int anchor = 0, opacity = 0;
        bool locked = false;
        std::vector<Option> options;
        std::vector<ThemeCard> widgetThemes;  // "As global" and the themes, pictured with it (empty: it draws itself)
        int widgetStyle = 0;
        // Look
        std::vector<ThemeCard> themes;
        int style = 0;
        bool transparent = false;
        bool gazeDim = false;
        int allAnchor = -1;        // where its widgets not on your head stay (-1 = not all the same)
        bool drawsItself = false;  // an external plugin: the theme is a hint it may follow
        // Presets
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
        // Settings
        std::vector<Option> settings;
        // Shortcuts
        std::vector<ShortcutRow> shortcuts;
        int captureRow = -1, captureColumn = -1;  // this field waits for a key or button
        std::wstring shortcutNote;
        bool shortcutNoteWarn = false;
        // About
        std::wstring aboutText;
        std::vector<AboutRow> about;
        bool removable = false;
        bool removeConfirm = false;  // waiting for "remove"
        // Import
        std::vector<std::wstring> imports;
        bool operator==(const State&) const = default;
    };

    // Draws a widget picture (key from a Thumbnail) into a canvas of the thumbnail's size.
    using ThumbnailPainter = std::function<void(const std::string& key, widgets::Canvas& canvas)>;

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();
    void setThumbnailPainter(ThumbnailPainter painter) { m_painter = std::move(painter); }

    WidgetsHit hitTest(float u, float v, const State& state) const;
    // How far the shown list scrolls (pixels).
    static float maxScroll(const State& state);

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    struct Cached {
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        uint64_t version = 0;
        int width = 0, height = 0;
        bool used = false;
    };

    void draw(const State& s);
    void prepareThumbnails(const State& s);
    void drawThumbnail(const widgets::Thumbnail& t, const D2D1_RECT_F& area);
    void drawPlugins(const State& s);
    void drawPluginHeader(const State& s);
    void drawWidgets(const State& s);
    void drawWidget(const State& s);
    void drawLook(const State& s);
    void drawThemeCard(const D2D1_RECT_F& c, const ThemeCard& t, bool selected, WidgetsControl control, int index, float picH,
                       const State& s);
    void drawPresets(const State& s);
    void drawSettings(const State& s);
    void drawShortcuts(const State& s);
    void drawAbout(const State& s);
    void drawNewPreset(const State& s);
    void drawImport(const State& s);
    void drawTab(const D2D1_RECT_F& r, int index, const wchar_t* label, bool active, const State& s);
    void drawButton(const D2D1_RECT_F& r, WidgetsControl control, const wchar_t* icon, const std::wstring& label,
                    bool on, const State& s, int index = -1, bool enabled = true);
    void drawSwitch(const D2D1_RECT_F& r, bool on, bool enabled);
    void drawToggleRow(float y, WidgetsControl control, const wchar_t* label, bool on, const State& s,
                       const std::wstring& note = L"", bool enabled = true);
    void drawChoice(float y, WidgetsControl control, const std::wstring& label, const std::vector<std::wstring>& choices,
                    int selected, const State& s, int indexBase = 0);
    void drawText(const std::wstring& text, const D2D1_RECT_F& r, IDWriteTextFormat* format, const D2D1_COLOR_F& color);
    void card(const D2D1_RECT_F& r, bool hover, bool pressed, bool selected = false);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_tabFormat, m_labelFormat, m_buttonFormat, m_noteFormat, m_iconFormat,
        m_listFormat, m_detailFormat, m_headFormat, m_paraFormat, m_choiceFormat, m_fieldFormat, m_closeIconFormat,
        m_smallFormat, m_cardTitleFormat, m_keyFormat, m_smallIconFormat;
    State m_drawn;
    bool m_hasImage = false;
    ThumbnailPainter m_painter;
    std::map<std::string, Cached> m_thumbs;
};

}  // namespace pd
