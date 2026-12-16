#include "inputcode.h"

#include <objbase.h>

#include <cwchar>
#include <vector>

namespace pd {

namespace {

std::wstring keyName(UINT vk) {
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return L"Num " + std::to_wstring(vk - VK_NUMPAD0);
    switch (vk) {
        case VK_SNAPSHOT: return L"Print Screen";
        case VK_PAUSE: return L"Pause";
        case VK_SCROLL: return L"Scroll Lock";
        case VK_NUMLOCK: return L"Num Lock";
        case VK_CAPITAL: return L"Caps Lock";
        case VK_SPACE: return L"Space";
        case VK_RETURN: return L"Enter";
        case VK_BACK: return L"Backspace";
        case VK_TAB: return L"Tab";
        case VK_ESCAPE: return L"Esc";
        case VK_INSERT: return L"Insert";
        case VK_DELETE: return L"Delete";
        case VK_HOME: return L"Home";
        case VK_END: return L"End";
        case VK_PRIOR: return L"Page Up";
        case VK_NEXT: return L"Page Down";
        case VK_LEFT: return L"Left";
        case VK_RIGHT: return L"Right";
        case VK_UP: return L"Up";
        case VK_DOWN: return L"Down";
        case VK_MULTIPLY: return L"Num *";
        case VK_ADD: return L"Num +";
        case VK_SUBTRACT: return L"Num -";
        case VK_DECIMAL: return L"Num .";
        case VK_DIVIDE: return L"Num /";
        case VK_APPS: return L"Menu";
        case VK_MEDIA_PLAY_PAUSE: return L"Play / Pause";
        case VK_MEDIA_NEXT_TRACK: return L"Next track";
        case VK_MEDIA_PREV_TRACK: return L"Previous track";
        case VK_MEDIA_STOP: return L"Stop";
        case VK_VOLUME_MUTE: return L"Mute";
        case VK_VOLUME_DOWN: return L"Volume down";
        case VK_VOLUME_UP: return L"Volume up";
        default: break;
    }
    // Punctuation and the rest: what this keyboard layout calls the key.
    wchar_t buf[64] = {};
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    if (scan != 0 && GetKeyNameTextW(static_cast<LONG>(scan << 16), buf, 64) > 0) return buf;
    wchar_t hex[16];
    swprintf(hex, 16, L"Key 0x%02X", vk);
    return hex;
}

const wchar_t* padButtonName(uint16_t code) {
    switch (code) {
        case 0: return L"D-pad up";
        case 1: return L"D-pad down";
        case 2: return L"D-pad left";
        case 3: return L"D-pad right";
        case 4: return L"Menu";
        case 5: return L"View";
        case 6: return L"Left stick";
        case 7: return L"Right stick";
        case 8: return L"LB";
        case 9: return L"RB";
        case 12: return L"A";
        case 13: return L"B";
        case 14: return L"X";
        case 15: return L"Y";
        case InputCode::kLeftTrigger: return L"LT";
        case InputCode::kRightTrigger: return L"RT";
        default: return nullptr;
    }
}

std::wstring guidText(const GUID& g) {
    wchar_t buf[64] = {};
    StringFromGUID2(g, buf, 64);
    return buf;
}

bool parseGuid(const std::wstring& text, GUID& out) { return SUCCEEDED(CLSIDFromString(text.c_str(), &out)); }

}  // namespace

bool InputCode::sameAs(const InputCode& o) const {
    if (kind != o.kind || code != o.code) return false;
    switch (kind) {
        case Kind::Key: return mods == o.mods;
        case Kind::Joystick: return IsEqualGUID(instance, o.instance) != 0;
        case Kind::Gamepad: return true;
        case Kind::None: return true;
    }
    return false;
}

std::wstring describeInput(const InputCode& c) {
    switch (c.kind) {
        case InputCode::Kind::None: return {};
        case InputCode::Kind::Key: {
            std::wstring s;
            if (c.mods & InputCode::kCtrl) s += L"Ctrl+";
            if (c.mods & InputCode::kAlt) s += L"Alt+";
            if (c.mods & InputCode::kShift) s += L"Shift+";
            if (c.mods & InputCode::kWin) s += L"Win+";
            return s + keyName(c.code);
        }
        case InputCode::Kind::Joystick: {
            std::wstring s = c.deviceName.empty() ? std::wstring(L"Controller") : c.deviceName;
            if (c.code >= InputCode::kHatBase) {
                const int hat = (c.code - InputCode::kHatBase) / 4, dir = (c.code - InputCode::kHatBase) % 4;
                static const wchar_t* kDirs[] = {L"up", L"right", L"down", L"left"};
                return s + L": Hat " + std::to_wstring(hat + 1) + L" " + kDirs[dir];
            }
            return s + L": Button " + std::to_wstring(c.code + 1);
        }
        case InputCode::Kind::Gamepad: {
            const wchar_t* name = padButtonName(c.code);
            return std::wstring(L"Xbox: ") + (name ? name : L"?");
        }
    }
    return {};
}

std::wstring serializeInput(const InputCode& c) {
    switch (c.kind) {
        case InputCode::Kind::None: return {};
        case InputCode::Kind::Key: return L"key:" + std::to_wstring(c.code) + L":" + std::to_wstring(c.mods);
        case InputCode::Kind::Joystick:
            return L"joy:" + guidText(c.instance) + L":" + guidText(c.product) + L":" + std::to_wstring(c.code) + L":" +
                   c.deviceName;
        case InputCode::Kind::Gamepad: return L"pad:" + std::to_wstring(c.code);
    }
    return {};
}

InputCode parseInput(const std::wstring& text) {
    // Split on ':' into at most `max` fields (the last one keeps the rest, colons and all).
    auto split = [&](size_t max) {
        std::vector<std::wstring> parts;
        size_t start = 0;
        while (parts.size() + 1 < max) {
            const size_t colon = text.find(L':', start);
            if (colon == std::wstring::npos) break;
            parts.push_back(text.substr(start, colon - start));
            start = colon + 1;
        }
        parts.push_back(text.substr(start));
        return parts;
    };
    auto number = [](const std::wstring& s, unsigned long max, unsigned long& out) {
        wchar_t* end = nullptr;
        out = std::wcstoul(s.c_str(), &end, 10);
        return !s.empty() && end && *end == 0 && out <= max;
    };
    InputCode c;
    unsigned long n = 0, m = 0;
    if (text.rfind(L"key:", 0) == 0) {
        const auto p = split(3);
        if (p.size() == 3 && number(p[1], 0xFE, n) && n != 0 && number(p[2], 15, m)) {
            c.kind = InputCode::Kind::Key;
            c.code = static_cast<uint16_t>(n);
            c.mods = static_cast<uint8_t>(m);
        }
    } else if (text.rfind(L"joy:", 0) == 0) {
        const auto p = split(5);
        if (p.size() == 5 && parseGuid(p[1], c.instance) && parseGuid(p[2], c.product) &&
            number(p[3], InputCode::kHatBase + 4 * 4 - 1, n)) {
            c.kind = InputCode::Kind::Joystick;
            c.code = static_cast<uint16_t>(n);
            c.deviceName = p[4];
        } else {
            c = {};
        }
    } else if (text.rfind(L"pad:", 0) == 0) {
        const auto p = split(2);
        if (p.size() == 2 && number(p[1], InputCode::kRightTrigger, n) && padButtonName(static_cast<uint16_t>(n))) {
            c.kind = InputCode::Kind::Gamepad;
            c.code = static_cast<uint16_t>(n);
        }
    }
    return c;
}

}  // namespace pd
