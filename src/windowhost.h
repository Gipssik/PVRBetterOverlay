#pragma once

// Desktop windows shown in VR on their own, next to the screens: a chat, a browser, a stream. Each is captured
// by itself (so it shows even while covered on the desktop) and drawn as its own quad layer.
//
//   - Added from the Windows sheet (the list of open windows: it goes beside the screens), or by pointing at a
//     window on a monitor with grip + trigger: it comes out of the screen towards you, held by that hand.
//   - While the overlay is shown, every window shows and works like the screens: the laser moves the Windows
//     cursor over it, the trigger clicks (the window is brought to the front first), the stick scrolls.
//   - Pointing at a window shows its bar underneath (grab to move; pin; settings; remove) and resize corners.
//     While moving one (trigger on the bar, or grip + trigger on the window), the stick changes its size (up /
//     down) and distance (left / right), like a widget. A corner resizes it.
//   - Pinned windows also show while the overlay is hidden, over games, without bars and without input.
//   - A window minimized on the PC can't be captured: it keeps its last image, dimmed and labeled "Minimized",
//     and its bar gets a Restore button.
//   - In place (relative to the recentered pose, like the screens) or with your head.
//
// The list is saved in %LOCALAPPDATA%\PVRBetterOverlay\windows.json. A window that closes keeps its entry and
// comes back to its spot when its app opens it again (same exe and window class; the title too, unless it's
// the app's only window).

#include <d2d1_1.h>
#include <d3d11.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include "capture.h"
#include "eyelayer.h"
#include "input.h"
#include "quadlayer.h"
#include "windowbar.h"
#include "windowlist.h"
#include "windowmatch.h"
#include "windowsurface.h"

namespace pd {

inline constexpr int kWindowBarBase = 200;     // PanelTarget ids: the bar of window i
inline constexpr int kWindowCornerBase = 400;  // its resize corners: + i * 4 + corner (0 TL, 1 TR, 2 BL, 3 BR)

enum class WindowAnchor { World, Head };
inline constexpr float kWindowOpacities[] = {1.0f, 0.85f, 0.7f, 0.5f};
inline constexpr int kWindowOpacityCount = 4;

class WindowHost {
public:
    WindowHost();
    ~WindowHost();

    // With a null session nothing is shown (tests); windows.json is still read.
    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context,
                    const winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice& winrtDevice, bool srgb);
    void shutdown();

    struct Frame {
        double now = 0;
        float dt = 0;
        Pose head;
        bool headValid = false;
        Pose anchor;  // the recentered pose
        bool anchorValid = false;
        bool overlayVisible = false;  // screens and toolbar shown: every window shows and takes input
        bool arranging = false;       // widgets are being arranged: windows step aside like the screens
        bool recording = false;       // layers are drawn into an eye buffer: give them mipmapped images
        // For new windows: meters per desktop pixel of the screens, and where the screens are (anchor space).
        float metersPerPixel = 0.0006f;
        AngleSpan screens{-0.5f, 0.5f};
        float screensDistance = 1.4f, screensY = -0.1f;
    };
    void update(const Frame& frame);

    // A pinned window shows over a game: keeps the overlay composited.
    bool wantComposited() const;
    // While the overlay is shown: window contents (for the mouse), and their bars and corners (UI).
    void screenTargets(std::vector<ScreenTarget>& out) const;
    void panelTargets(std::vector<PanelTarget>& out) const;

    struct Action {
        enum class Kind { None, OpenPage } kind = Kind::None;
        size_t window = 0;
    };
    // After PointerInput::update: the bars, moving, resizing, pulling windows out of the monitors (`monitors`:
    // the screen targets of the monitors).
    Action handleInput(const HandRay rays[2], const pvrInputState& input, const std::vector<ScreenTarget>& monitors,
                       const std::function<void(int)>& haptic);
    bool grabbing(int hand) const { return m_grab[hand].entry >= 0; }
    bool grabbing() const { return grabbing(0) || grabbing(1); }

    // What to draw: windows, then their bars.
    void layers(std::vector<QuadLayer>& out) const;
    // Resize corners of the windows pointed at (lasers layer).
    void outlines(std::vector<Ribbon>& out) const;

    // ---- The Windows sheet ----
    struct Info {
        std::wstring title, exe;
        bool present = false;    // its window is open
        bool onDesktop = false;  // ...and shown (not hidden in the tray, not on another virtual desktop)
        bool minimized = false;
        bool failed = false;     // Windows refused to capture it
        bool pinned = false;
        WindowAnchor anchor = WindowAnchor::World;
        int opacity = 0;
    };
    size_t count() const { return m_entries.size(); }
    Info info(size_t i) const;
    HWND hwnd(size_t i) const { return i < m_entries.size() ? m_entries[i]->hwnd : nullptr; }
    int find(HWND hwnd) const;

    // Open windows that can be added, front first (refreshed by refreshOpenWindows).
    const std::vector<DesktopWindow>& openWindows() const { return m_open; }
    void refreshOpenWindows();
    // Adds a window beside the screens. False if it's already there or can't be shown.
    bool add(HWND hwnd);
    void remove(size_t i);
    void setPinned(size_t i, bool pinned);
    void setAnchor(size_t i, WindowAnchor anchor);
    void setOpacity(size_t i, int index);
    void resetPlacement(size_t i);
    // Restores it if minimized and brings it to the front on the desktop.
    void showOnDesktop(size_t i);
    // Un-minimizes it (it can be captured again) without bringing it to the front or taking the focus.
    void restore(size_t i);

private:
    struct Entry {
        // Saved.
        WindowKey key;
        bool pinned = false;
        WindowAnchor anchor = WindowAnchor::World;
        bool placed = false;
        Pose pose;  // relative to the recentered pose (World) or the head (Head)
        float widthM = 0;
        int opacity = 0;
        // The window, while it's open.
        HWND hwnd = nullptr;
        std::unique_ptr<GraphicsCapture> capture;
        std::unique_ptr<WindowSurface> surface;
        bool failed = false;
        bool onDesktop = false, minimized = false;
        RECT frame{};          // desktop pixels
        float cornerPx = 0;    // the window's corner radius, in its pixels
        float drawnOpacity = -1;
        double nextRedraw = 0;
        // This frame.
        bool shown = false;
        Pose world;
        float heightM = 0;
        double barUntil = 0;  // its bar shows until then (pointed at recently)
    };
    struct Grab {
        int entry = -1;
        float distance = 0;  // along the ray
        Vec3 offset;         // ray point -> window center, world
        int corner = -1;     // resizing from this corner
        float startWidth = 0, startX = 0, startY = 0;
    };
    struct Press {
        int entry = -1;
        BarElement element = BarElement::None;
    };
    struct BarSlot {
        WindowBar bar;
        bool ok = false;
        int entry = -1;
        WindowBar::State state;
        bool ready = false;
    };

    void bindWindows(bool force);
    bool bind(Entry& e, HWND hwnd);
    void unbind(Entry& e);
    void refreshWindowState(Entry& e);
    void placeDefault(Entry& e);
    void updateImage(Entry& e);
    float aspect(const Entry& e) const;  // height / width
    float opacityOf(const Entry& e) const;
    PanelTarget barTarget(size_t i) const;
    PanelTarget cornerTarget(size_t i, int corner) const;
    bool barShown(size_t i) const;
    void assignBars();
    bool pullOut(HWND hwnd, int hand, const HandRay& ray, const std::vector<ScreenTarget>& monitors);
    void startMove(int hand, int entry, const HandRay& ray, Vec3 center);
    void load();
    void save();
    void changed();

    pvrSessionHandle m_session = nullptr;
    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice m_winrtDevice{nullptr};
    winrt::com_ptr<ID2D1Factory1> m_d2dFactory;
    winrt::com_ptr<ID2D1DeviceContext> m_d2d;
    bool m_srgb = true;
    std::wstring m_path;

    std::vector<std::unique_ptr<Entry>> m_entries;
    std::vector<DesktopWindow> m_open;
    Frame m_frame;
    Pose m_anchor;
    double m_nextBind = 0, m_nextState = 0;
    double m_saveAt = -1;

    Grab m_grab[2];
    Press m_press[2];
    int m_hoverEntry[2] = {-1, -1};   // window (content, bar or corner) each hand points at
    int m_hoverBar[2] = {-1, -1};     // bar each hand points at
    BarElement m_hoverElement[2] = {BarElement::None, BarElement::None};
    int m_hoverCorner[2] = {-1, -1};  // entry * 4 + corner
    int m_hoverContent[2] = {-1, -1};
    BarSlot m_bars[2];
};

}  // namespace pd
