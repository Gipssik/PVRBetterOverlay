#include "windowlist.h"

#include <dwmapi.h>

#include <algorithm>
#include <chrono>

#include "log.h"

namespace pd {

namespace {
std::wstring exeOf(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    std::wstring name;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, path, &size)) {
            name.assign(path, size);
            name = name.substr(name.find_last_of(L"\\/") + 1);
            for (auto& c : name) c = static_cast<wchar_t>(towlower(c));
        }
        CloseHandle(p);
    }
    return name;
}

bool cloaked(HWND hwnd) {
    DWORD value = 0;
    return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &value, sizeof value)) && value != 0;
}

bool shellWindow(const std::wstring& cls) {
    return cls == L"Progman" || cls == L"WorkerW" || cls == L"Shell_TrayWnd" || cls == L"Shell_SecondaryTrayWnd" ||
           cls == L"Windows.UI.Core.CoreWindow" || cls == L"XamlExplorerHostIslandWindow";
}

enum class Kind { None, App, Panel };

// What Alt+Tab lists (unowned or app windows, not tool windows), or else a panel: owned or a tool window, but
// with a frame of its own (a title bar or a resizable border) and big enough to be one. Menus, tooltips,
// drop-downs and notifications have neither. Visible and not cloaked either way.
Kind kindOf(HWND hwnd) {
    if (!IsWindowVisible(hwnd) || cloaked(hwnd)) return Kind::None;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    RECT r{};
    if (!windowFrame(hwnd, r)) return Kind::None;
    const LONG w = r.right - r.left, h = r.bottom - r.top;
    if (w < 40 || h < 40) return Kind::None;
    if ((ex & WS_EX_APPWINDOW) || (!(ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) && !GetWindow(hwnd, GW_OWNER))) {
        return Kind::App;
    }
    if (ex & WS_EX_NOACTIVATE) return Kind::None;  // can't take clicks as a window
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const bool framed = (style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME);
    return framed && w >= 120 && h >= 80 ? Kind::Panel : Kind::None;
}

BOOL CALLBACK collect(HWND hwnd, LPARAM user) {
    auto* list = reinterpret_cast<std::vector<DesktopWindow>*>(user);
    DesktopWindow w;
    if (kindOf(hwnd) != Kind::None && describeWindow(hwnd, w)) list->push_back(std::move(w));
    return TRUE;
}

void ensureMessageQueue() {
    // AttachThreadInput needs both threads to have a message queue; ours has none until it peeks.
    MSG msg;
    PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
}

DWORD integrityOf(HANDLE process) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return 0;
    DWORD level = 0;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buffer[64];
    DWORD size = 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof buffer, &size)) {
        const auto* label = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buffer);
        const DWORD count = *GetSidSubAuthorityCount(label->Label.Sid);
        if (count > 0) level = *GetSidSubAuthority(label->Label.Sid, count - 1);
    }
    CloseHandle(token);
    return level;
}

void tapAlt() {
    // Windows lets the process that sent the last input set the foreground window. A lone Alt press and
    // release is the usual harmless way to become that process.
    INPUT in[2] = {};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = VK_MENU;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}
}  // namespace

std::wstring windowTitle(HWND hwnd) {
    wchar_t buf[512] = {};
    const int n = GetWindowTextW(hwnd, buf, 512);
    return std::wstring(buf, std::max(n, 0));
}

bool windowFrame(HWND hwnd, RECT& out) {
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &out, sizeof out))) return true;
    return GetWindowRect(hwnd, &out) != 0;
}

bool describeWindow(HWND hwnd, DesktopWindow& out) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return false;
    wchar_t cls[256] = {};
    GetClassNameW(hwnd, cls, 256);
    out.cls = cls;
    if (shellWindow(out.cls)) return false;
    out.hwnd = hwnd;
    out.title = windowTitle(hwnd);
    if (out.title.empty()) return false;
    out.exe = exeOf(hwnd);
    out.minimized = IsIconic(hwnd) != 0;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    out.panel = !(ex & WS_EX_APPWINDOW) && ((ex & WS_EX_TOOLWINDOW) || GetWindow(hwnd, GW_OWNER));
    return true;
}

bool windowOnDesktop(HWND hwnd) { return IsWindow(hwnd) && IsWindowVisible(hwnd) && !cloaked(hwnd); }

std::vector<DesktopWindow> listDesktopWindows() {
    std::vector<DesktopWindow> list;
    EnumWindows(collect, reinterpret_cast<LPARAM>(&list));
    return list;
}

HWND windowAt(POINT pixel) {
    HWND hwnd = WindowFromPoint(pixel);
    if (!hwnd) return nullptr;
    hwnd = GetAncestor(hwnd, GA_ROOT);
    // A panel (OBS's undocked chat) is taken itself; a menu or popup stands for the window that owns it.
    for (HWND owner; hwnd && kindOf(hwnd) == Kind::None && (owner = GetWindow(hwnd, GW_OWNER)) != nullptr;) hwnd = owner;
    DesktopWindow w;
    if (!hwnd || kindOf(hwnd) == Kind::None || !describeWindow(hwnd, w)) return nullptr;
    return hwnd;
}

HWND topLevelAt(POINT pixel) {
    const HWND hwnd = WindowFromPoint(pixel);
    return hwnd ? GetAncestor(hwnd, GA_ROOT) : nullptr;
}

bool inputBlockedBy(HWND hwnd) {
    static const DWORD ours = integrityOf(GetCurrentProcess());
    static HWND lastHwnd = nullptr;
    static DWORD lastPid = 0;
    static bool lastBlocked = false;
    static auto lastCheck = std::chrono::steady_clock::time_point{};
    if (!hwnd) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const auto now = std::chrono::steady_clock::now();
    if (hwnd == lastHwnd && pid == lastPid && now - lastCheck < std::chrono::seconds(2)) return lastBlocked;
    bool blocked = false;
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        const DWORD theirs = integrityOf(p);
        blocked = ours != 0 && theirs > ours;
        CloseHandle(p);
    }
    lastHwnd = hwnd;
    lastPid = pid;
    lastBlocked = blocked;
    lastCheck = now;
    return blocked;
}

bool focusWindow(HWND hwnd) {
    if (!IsWindow(hwnd)) return false;
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    if (GetForegroundWindow() == hwnd) return true;

    SetForegroundWindow(hwnd);
    if (GetForegroundWindow() != hwnd) {
        // Borrow the foreground thread's input state for a moment.
        ensureMessageQueue();
        const DWORD self = GetCurrentThreadId();
        const DWORD front = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
        const bool attached = front && front != self && AttachThreadInput(self, front, TRUE);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        if (attached) AttachThreadInput(self, front, FALSE);
    }
    if (GetForegroundWindow() != hwnd) {
        tapAlt();
        SetForegroundWindow(hwnd);
    }
    const bool ok = GetForegroundWindow() == hwnd;
    if (!ok) {
        // At least on top, so a click lands on it (the click then activates it).
        SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        LOG("windows: couldn't bring \"%ls\" to the front (raised it instead)", windowTitle(hwnd).c_str());
    }
    return ok;
}

bool moveOntoScreen(HWND hwnd) {
    if (!IsWindow(hwnd) || IsZoomed(hwnd) || IsIconic(hwnd)) return false;
    RECT frame{};
    if (!windowFrame(hwnd, frame)) return false;
    const POINT corners[4] = {{frame.left, frame.top}, {frame.right - 1, frame.top}, {frame.left, frame.bottom - 1},
                              {frame.right - 1, frame.bottom - 1}};
    bool inside = true;
    for (const auto& c : corners) inside = inside && MonitorFromPoint(c, MONITOR_DEFAULTTONULL) != nullptr;
    if (inside) return false;

    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    const RECT& work = mi.rcWork;
    const LONG w = frame.right - frame.left, h = frame.bottom - frame.top;
    if (w > work.right - work.left || h > work.bottom - work.top) return false;  // doesn't fit: leave it
    const LONG dx = frame.left < work.left ? work.left - frame.left : frame.right > work.right ? work.right - frame.right : 0;
    const LONG dy = frame.top < work.top ? work.top - frame.top : frame.bottom > work.bottom ? work.bottom - frame.bottom : 0;
    if (dx == 0 && dy == 0) return false;
    RECT outer{};
    GetWindowRect(hwnd, &outer);  // SetWindowPos wants the outer rect, invisible borders included
    const bool ok = SetWindowPos(hwnd, nullptr, outer.left + dx, outer.top + dy, 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != 0;
    LOG("windows: moved \"%ls\" onto the screen by (%ld, %ld)%s", windowTitle(hwnd).c_str(), dx, dy, ok ? "" : " (failed)");
    return ok;
}

}  // namespace pd
