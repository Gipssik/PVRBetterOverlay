#pragma once

// The "Windows" sheet above the toolbar: desktop windows shown in VR on their own.
//   In VR:        the windows added, each with its pin switch (shows over games); a window's page has where it
//                 stays, its opacity, reset, show on the desktop and remove
//   Add a window: the windows open on this PC; pick one to show it beside the screens
// The overlay owns all values; this class lays out, hit tests and draws (like WidgetsPanel).

#include <string>
#include <vector>

#include "uisurface.h"

namespace pd {

enum class WindowsControl {
    None,
    TabAdded,
    TabOpen,
    Close,
    Back,
    RowPin,     // index = row
    RowOpen,    // index = row
    OpenItem,   // index = row of the open windows
    Pinned,
    Anchor,     // index = choice
    Opacity,    // index = choice
    ResetPlace,
    ShowOnDesktop,
    Remove,
};

struct WindowsHit {
    WindowsControl control = WindowsControl::None;
    int index = -1;
    bool operator==(const WindowsHit&) const = default;
};

enum class WindowsTab { Added, Open };
enum class WindowsView { List, Window };

class WindowsPanel {
public:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 1000;

    struct Row {
        std::wstring name, detail;
        bool pinned = false;
        bool present = true;  // its window is open
        bool operator==(const Row&) const = default;
    };
    struct OpenRow {
        std::wstring title, exe;
        bool added = false;
        bool operator==(const OpenRow&) const = default;
    };

    struct State {
        WindowsTab tab = WindowsTab::Added;
        WindowsView view = WindowsView::List;
        WindowsHit hover, pressed;
        float scroll = 0;  // pixels, of whichever list is shown
        std::vector<Row> rows;
        std::vector<OpenRow> open;
        // A window's page
        std::wstring title, detail;
        bool present = false, pinned = false;
        int anchor = 0, opacity = 0;
        std::wstring message;
        bool messageError = false;
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    WindowsHit hitTest(float u, float v, const State& state) const;
    static float maxScroll(const State& state);

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);
    void drawAdded(const State& s);
    void drawOpen(const State& s);
    void drawWindow(const State& s);
    void drawTab(const D2D1_RECT_F& r, WindowsControl control, const wchar_t* label, bool active, const State& s);
    void drawButton(const D2D1_RECT_F& r, WindowsControl control, const wchar_t* icon, const std::wstring& label, bool on,
                    const State& s, bool enabled = true, bool danger = false);
    void drawSwitch(const D2D1_RECT_F& r, bool on, bool enabled);
    void drawChoice(float y, WindowsControl control, const std::wstring& label, const std::vector<std::wstring>& choices,
                    int selected, const State& s);
    void drawText(const std::wstring& text, const D2D1_RECT_F& r, IDWriteTextFormat* format, const D2D1_COLOR_F& color);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_tabFormat, m_labelFormat, m_buttonFormat, m_noteFormat, m_iconFormat, m_listFormat,
        m_detailFormat, m_headFormat, m_paraFormat, m_choiceFormat, m_closeIconFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
