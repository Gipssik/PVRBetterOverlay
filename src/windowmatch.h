#pragma once

// Pure logic behind the windows shown in VR (no Windows calls, so it can be unit tested):
//  - finding the open window a saved entry belongs to after a restart, or after its app was closed and opened
//    again;
//  - placing a new window beside the screens without covering the windows already there.

#include <string>
#include <vector>

namespace pd {

// What identifies a window across restarts.
struct WindowKey {
    std::wstring exe;    // lower-case exe name, e.g. discord.exe
    std::wstring cls;    // window class
    std::wstring title;  // last seen title
    bool panel = false;  // a panel of another window (owned or a tool window), e.g. OBS's undocked chat
};

// For every saved entry, the index into `open` of the window it gets, or -1. `taken[i]` marks open windows
// already in use (by an entry bound earlier). An exact match (exe, class and title) wins; otherwise an entry
// takes a window of the same exe and class when that is the only such window left (titles change: a browser's
// follows its tab, a chat app's the conversation). Panels only match by title: an app's panels and its main
// window often share a class, and a closed panel mustn't take the main window. Entries are served in order,
// so earlier ones win ties.
std::vector<int> matchWindows(const std::vector<WindowKey>& saved, const std::vector<WindowKey>& open,
                              const std::vector<bool>& taken);

// A horizontal span seen from the viewer, as angles in radians (positive = to the right).
struct AngleSpan {
    float lo = 0, hi = 0;
};

// Center angle for a new window `width` radians wide: the first free spot right of the screens or left of
// them (whichever is nearer to straight ahead, right on a tie), keeping `gap` radians from the screens and
// from the `taken` spans of other windows.
float placeBeside(const AngleSpan& screens, float width, float gap, const std::vector<AngleSpan>& taken);

}  // namespace pd
