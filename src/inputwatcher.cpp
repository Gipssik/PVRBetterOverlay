#include "inputwatcher.h"

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <xinput.h>

#include <algorithm>
#include <cwchar>
#include <memory>
#include <string>
#include <unordered_set>

#include <winrt/base.h>

#include "keyinjector.h"
#include "log.h"

namespace pd {

namespace {

constexpr wchar_t kWindowClass[] = L"PVRBetterOverlay.InputWatcher";
constexpr ULONGLONG kRescanMs = 3000;      // look for plugged in / unplugged wheels
constexpr ULONGLONG kPadProbeMs = 2000;    // XInput is slow to ask about empty slots: only now and then
constexpr DWORD kPollMs = 8;               // ~120 Hz, so a quick button tap isn't missed

uint8_t modifierBit(USHORT vk) {
    switch (vk) {
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return InputCode::kCtrl;
        case VK_MENU: case VK_LMENU: case VK_RMENU: return InputCode::kAlt;
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return InputCode::kShift;
        case VK_LWIN: case VK_RWIN: return InputCode::kWin;
        default: return 0;
    }
}

// Which of a hat's four directions a POV value presses (diagonals press two).
uint8_t hatDirections(DWORD pov) {
    if (LOWORD(pov) == 0xFFFF) return 0;  // centered
    const DWORD a = pov % 36000;
    uint8_t bits = 0;
    if (a >= 31500 || a <= 4500) bits |= 1;          // up
    if (a >= 4500 && a <= 13500) bits |= 2;          // right
    if (a >= 13500 && a <= 22500) bits |= 4;         // down
    if (a >= 22500 && a <= 31500) bits |= 8;         // left
    return bits;
}

struct Joystick {
    winrt::com_ptr<IDirectInputDevice8W> device;
    GUID instance{}, product{};
    std::wstring name;
    BYTE buttons[128] = {};
    uint8_t hats[4] = {};
    bool primed = false;  // first state read: what's already held then isn't a press
};

struct Pad {
    bool connected = false, primed = false;
    WORD buttons = 0;
    bool lt = false, rt = false;
    ULONGLONG nextProbe = 0;
};

}  // namespace

// Everything the thread owns.
struct WatcherThread {
    InputWatcher* owner = nullptr;
    std::mutex* mutex = nullptr;
    std::vector<InputCode>* out = nullptr;
    std::vector<GUID>* connectedOut = nullptr;

    HWND window = nullptr;
    bool keyboardOn = false;
    std::unordered_set<uint32_t> keysDown;  // vk | scan << 8 | e0 << 16, to drop key repeat

    winrt::com_ptr<IDirectInput8W> dinput;
    std::vector<std::unique_ptr<Joystick>> joysticks;
    Pad pads[XUSER_MAX_COUNT];
    ULONGLONG nextRescan = 0;
    bool devicesOn = false;

    void emit(const InputCode& c) {
        std::lock_guard lock(*mutex);
        if (out->size() < 64) out->push_back(c);
    }

    // ---- keyboard ----
    void setKeyboard(bool on) {
        if (on == keyboardOn) return;
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01;  // generic desktop
        rid.usUsage = 0x06;      // keyboard
        rid.dwFlags = on ? RIDEV_INPUTSINK : RIDEV_REMOVE;
        rid.hwndTarget = on ? window : nullptr;
        if (!RegisterRawInputDevices(&rid, 1, sizeof rid)) {
            LOG("shortcuts: keyboard %s failed (%lu)", on ? "watch" : "unwatch", GetLastError());
            return;
        }
        keyboardOn = on;
        keysDown.clear();
        LOG("shortcuts: keyboard %s", on ? "watched" : "no longer watched");
    }

    uint8_t heldModifiers() {
        uint8_t mods = 0;
        for (auto it = keysDown.begin(); it != keysDown.end();) {
            const USHORT vk = static_cast<USHORT>(*it & 0xFF);
            const uint8_t bit = modifierBit(vk);
            // A release we never saw (it happened while we weren't watching): forget the key.
            if (bit && (GetAsyncKeyState(vk) & 0x8000) == 0) {
                it = keysDown.erase(it);
                continue;
            }
            mods |= bit;
            ++it;
        }
        return mods;
    }

    void onRawInput(HRAWINPUT handle) {
        RAWINPUT raw{};
        UINT size = sizeof raw;
        if (GetRawInputData(handle, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) return;
        if (raw.header.dwType != RIM_TYPEKEYBOARD) return;
        if (raw.data.keyboard.ExtraInformation == kVirtualKeyboardTag) return;  // typing there mustn't set off shortcuts
        const RAWKEYBOARD& kb = raw.data.keyboard;
        const USHORT vk = kb.VKey;
        if (vk == 0 || vk >= 0xFF) return;  // fake keys some sequences (Pause, Num Lock) come with
        const bool up = (kb.Flags & RI_KEY_BREAK) != 0;
        const uint32_t id = vk | (static_cast<uint32_t>(kb.MakeCode & 0xFF) << 8) | ((kb.Flags & RI_KEY_E0) ? 1u << 16 : 0u);
        if (up) {
            keysDown.erase(id);
            return;
        }
        if (!keysDown.insert(id).second) return;  // repeat
        if (modifierBit(vk)) return;              // modifiers only count together with a key
        InputCode c;
        c.kind = InputCode::Kind::Key;
        c.code = vk;
        c.mods = heldModifiers();
        emit(c);
    }

    // ---- wheels, button boxes, joysticks (DirectInput) ----
    static bool isXInputDevice(IDirectInputDevice8W* device) {
        // Xbox controllers show up in DirectInput too; XInput reads them (and tells the triggers apart).
        DIPROPGUIDANDPATH p{};
        p.diph.dwSize = sizeof p;
        p.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        p.diph.dwHow = DIPH_DEVICE;
        if (FAILED(device->GetProperty(DIPROP_GUIDANDPATH, &p.diph))) return false;
        std::wstring path = p.wszPath;
        std::transform(path.begin(), path.end(), path.begin(), ::towupper);
        return path.find(L"IG_") != std::wstring::npos;
    }

    void rescan() {
        if (!dinput) return;
        std::vector<DIDEVICEINSTANCEW> found;
        dinput->EnumDevices(
            DI8DEVCLASS_GAMECTRL,
            [](LPCDIDEVICEINSTANCEW d, LPVOID ctx) -> BOOL {
                static_cast<std::vector<DIDEVICEINSTANCEW>*>(ctx)->push_back(*d);
                return DIENUM_CONTINUE;
            },
            &found, DIEDFL_ATTACHEDONLY);

        // Gone ones.
        for (auto it = joysticks.begin(); it != joysticks.end();) {
            const bool present = std::any_of(found.begin(), found.end(),
                                             [&](const DIDEVICEINSTANCEW& d) { return IsEqualGUID(d.guidInstance, (*it)->instance); });
            if (present) {
                ++it;
                continue;
            }
            LOG("shortcuts: %ls unplugged", (*it)->name.c_str());
            (*it)->device->Unacquire();
            it = joysticks.erase(it);
        }
        // New ones.
        for (const auto& d : found) {
            const bool known = std::any_of(joysticks.begin(), joysticks.end(),
                                           [&](const auto& j) { return IsEqualGUID(j->instance, d.guidInstance); });
            if (known) continue;
            winrt::com_ptr<IDirectInputDevice8W> device;
            if (FAILED(dinput->CreateDevice(d.guidInstance, device.put(), nullptr))) continue;
            if (isXInputDevice(device.get())) continue;
            if (FAILED(device->SetDataFormat(&c_dfDIJoystick2)) ||
                FAILED(device->SetCooperativeLevel(window, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE))) {
                LOG("shortcuts: can't read %ls", d.tszProductName);
                continue;
            }
            auto j = std::make_unique<Joystick>();
            j->device = device;
            j->instance = d.guidInstance;
            j->product = d.guidProduct;
            j->name = d.tszProductName;
            device->Acquire();
            LOG("shortcuts: watching %ls", j->name.c_str());
            joysticks.push_back(std::move(j));
        }
        std::vector<GUID> ids;
        for (const auto& j : joysticks) ids.push_back(j->instance);
        std::lock_guard lock(*mutex);
        *connectedOut = std::move(ids);
    }

    void pollJoysticks() {
        for (auto& j : joysticks) {
            HRESULT hr = j->device->Poll();
            if (FAILED(hr)) {
                j->device->Acquire();
                hr = j->device->Poll();
            }
            DIJOYSTATE2 st{};
            if (FAILED(j->device->GetDeviceState(sizeof st, &st))) {
                j->primed = false;
                continue;
            }
            for (int b = 0; b < 128; ++b) {
                const bool down = (st.rgbButtons[b] & 0x80) != 0;
                if (down && !(j->buttons[b] & 0x80) && j->primed) emitJoystick(*j, static_cast<uint16_t>(b));
                j->buttons[b] = st.rgbButtons[b];
            }
            for (int h = 0; h < 4; ++h) {
                const uint8_t dirs = hatDirections(st.rgdwPOV[h]);
                const uint8_t pressed = static_cast<uint8_t>(dirs & ~j->hats[h]);
                for (int d = 0; d < 4 && j->primed; ++d) {
                    if (pressed & (1 << d)) emitJoystick(*j, static_cast<uint16_t>(InputCode::kHatBase + h * 4 + d));
                }
                j->hats[h] = dirs;
            }
            j->primed = true;
        }
    }

    void emitJoystick(const Joystick& j, uint16_t code) {
        InputCode c;
        c.kind = InputCode::Kind::Joystick;
        c.code = code;
        c.instance = j.instance;
        c.product = j.product;
        c.deviceName = j.name;
        emit(c);
    }

    // ---- Xbox-style controllers (XInput) ----
    void pollPads(ULONGLONG now) {
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            Pad& p = pads[i];
            if (!p.connected && now < p.nextProbe) continue;
            XINPUT_STATE st{};
            if (XInputGetState(i, &st) != ERROR_SUCCESS) {
                if (p.connected) LOG("shortcuts: Xbox controller %lu disconnected", i + 1);
                p = {};
                p.nextProbe = now + kPadProbeMs;
                continue;
            }
            if (!p.connected) LOG("shortcuts: Xbox controller %lu connected", i + 1);
            p.connected = true;
            const WORD pressed = static_cast<WORD>(st.Gamepad.wButtons & ~p.buttons);
            // Triggers count as pressed past halfway, released below a quarter.
            const bool lt = p.lt ? st.Gamepad.bLeftTrigger > 64 : st.Gamepad.bLeftTrigger > 128;
            const bool rt = p.rt ? st.Gamepad.bRightTrigger > 64 : st.Gamepad.bRightTrigger > 128;
            if (p.primed) {
                for (uint16_t b = 0; b < 16; ++b) {
                    if (pressed & (1u << b)) emitPad(b);
                }
                if (lt && !p.lt) emitPad(InputCode::kLeftTrigger);
                if (rt && !p.rt) emitPad(InputCode::kRightTrigger);
            }
            p.buttons = st.Gamepad.wButtons;
            p.lt = lt;
            p.rt = rt;
            p.primed = true;
        }
    }

    void emitPad(uint16_t code) {
        InputCode c;
        c.kind = InputCode::Kind::Gamepad;
        c.code = code;
        emit(c);
    }

    void setDevices(bool on) {
        if (on == devicesOn) return;
        devicesOn = on;
        if (!on) {
            for (auto& j : joysticks) j->device->Unacquire();
            joysticks.clear();
            for (auto& p : pads) p = {};
            std::lock_guard lock(*mutex);
            connectedOut->clear();
        }
        nextRescan = 0;
        LOG("shortcuts: wheels and controllers %s", on ? "watched" : "no longer watched");
    }
};

namespace {
LRESULT CALLBACK watcherProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INPUT) {
        if (auto* t = reinterpret_cast<WatcherThread*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA))) {
            t->onRawInput(reinterpret_cast<HRAWINPUT>(lp));
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}  // namespace

InputWatcher::~InputWatcher() { stop(); }

void InputWatcher::start() {
    if (m_running) return;
    m_running = true;
    m_thread = std::thread([this] { run(); });
}

void InputWatcher::stop() {
    m_running = false;
    if (m_thread.joinable()) m_thread.join();
}

void InputWatcher::setWanted(bool keyboard, bool devices) {
    m_wantKeyboard = keyboard;
    m_wantDevices = devices;
}

std::vector<InputCode> InputWatcher::drain() {
    std::lock_guard lock(m_mutex);
    std::vector<InputCode> out;
    out.swap(m_pressed);
    return out;
}

bool InputWatcher::connected(const GUID& instance) const {
    std::lock_guard lock(m_mutex);
    return std::any_of(m_connected.begin(), m_connected.end(), [&](const GUID& g) { return IsEqualGUID(g, instance) != 0; });
}

void InputWatcher::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    WatcherThread t;
    t.owner = this;
    t.mutex = &m_mutex;
    t.out = &m_pressed;
    t.connectedOut = &m_connected;

    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = watcherProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);
    // A hidden top-level window: Raw Input sends keys to it, DirectInput wants one for background access.
    t.window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kWindowClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                               wc.hInstance, nullptr);
    if (!t.window) {
        LOG("shortcuts: no input window (%lu)", GetLastError());
        CoUninitialize();
        return;
    }
    SetWindowLongPtrW(t.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&t));
    if (FAILED(DirectInput8Create(wc.hInstance, DIRECTINPUT_VERSION, IID_IDirectInput8W, t.dinput.put_void(), nullptr))) {
        LOG("shortcuts: DirectInput unavailable; wheels and joysticks won't work");
    }

    while (m_running) {
        t.setKeyboard(m_wantKeyboard);
        t.setDevices(m_wantDevices);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, t.devicesOn ? kPollMs : 50, QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (!t.devicesOn) continue;
        const ULONGLONG now = GetTickCount64();
        if (now >= t.nextRescan) {
            t.nextRescan = now + kRescanMs;
            t.rescan();
        }
        t.pollJoysticks();
        t.pollPads(now);
    }

    t.setKeyboard(false);
    t.setDevices(false);
    t.dinput = nullptr;
    SetWindowLongPtrW(t.window, GWLP_USERDATA, 0);
    DestroyWindow(t.window);
    UnregisterClassW(kWindowClass, wc.hInstance);
    CoUninitialize();
}

}  // namespace pd
