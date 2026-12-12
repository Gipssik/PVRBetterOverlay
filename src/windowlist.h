#pragma once

// The desktop windows side of "windows in VR": which windows can be added (the ones Alt+Tab shows), where a
// window is on the desktop, and handing it the keyboard focus.

#include <windows.h>

#include <string>
#include <vector>

namespace pd {

struct DesktopWindow {
    HWND hwnd = nullptr;
    std::wstring title;
    std::wstring exe;  // lower-case file name
    std::wstring cls;
    bool minimized = false;
    bool panel = false;  // not in Alt+Tab: owned by another window or a tool window (undocked panels, dialogs)
};

// Top-level windows that can be added, in Z order (front first): the ones a user would switch to with Alt+Tab,
// and panels with a frame of their own (an app's undocked panels, like OBS's chat, and its dialogs; not menus
// or tooltips). All visible, not cloaked, with a title. Leaves out this process's own windows and the shell's
// (taskbar, desktop).
std::vector<DesktopWindow> listDesktopWindows();

// Fills in what identifies the window. False if it can't be shown in VR (gone, a shell window, ours, ...).
bool describeWindow(HWND hwnd, DesktopWindow& out);
// Whether it is (still) shown on the desktop: exists, visible and not cloaked (another virtual desktop, a UWP
// app suspended in the background).
bool windowOnDesktop(HWND hwnd);
std::wstring windowTitle(HWND hwnd);

// The visible bounds in physical desktop pixels (without the invisible resize borders): the area its
// capture shows.
bool windowFrame(HWND hwnd, RECT& out);

// The top-level window that shows at a desktop pixel, if it is one that can be added (a menu or popup stands
// for the window that owns it).
HWND windowAt(POINT pixel);

// The top-level window at a desktop pixel, whatever it is (the desktop itself included).
HWND topLevelAt(POINT pixel);

// Whether Windows drops our mouse and keyboard input while it is in front (UIPI): its process runs at a higher
// integrity level than ours, like an app run as administrator or Task Manager. Then even the cursor can't be
// moved, over any screen. Cached for a moment, so it can be asked every frame.
bool inputBlockedBy(HWND hwnd);

// Brings it to the front and gives it the keyboard focus (restoring it if minimized). Windows only lets the
// foreground app do that, so this tries the usual ways in turn. True if it ended up in front.
bool focusWindow(HWND hwnd);

// A window partly off the screens can't be clicked there (the cursor stops at the edge): moves it fully onto
// the screen it is mostly on, if it fits. Maximized windows are left alone. True if it moved.
bool moveOntoScreen(HWND hwnd);

}  // namespace pd
