#include "keyboardlayout.h"

namespace pd {

namespace {
// Windows virtual-key codes (WinUser.h), spelled out so this file needs no Windows headers.
enum : uint16_t {
    VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0D, VK_CAPITAL = 0x14, VK_ESCAPE = 0x1B, VK_SPACE = 0x20,
    VK_PRIOR = 0x21, VK_NEXT = 0x22, VK_END = 0x23, VK_HOME = 0x24, VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27,
    VK_DOWN = 0x28, VK_SNAPSHOT = 0x2C, VK_DELETE = 0x2E, VK_LWIN = 0x5B, VK_APPS = 0x5D, VK_F1 = 0x70,
    VK_LSHIFT = 0xA0, VK_RSHIFT = 0xA1, VK_LCONTROL = 0xA2, VK_RCONTROL = 0xA3, VK_LMENU = 0xA4, VK_RMENU = 0xA5,
    VK_OEM_1 = 0xBA, VK_OEM_PLUS = 0xBB, VK_OEM_COMMA = 0xBC, VK_OEM_MINUS = 0xBD, VK_OEM_PERIOD = 0xBE,
    VK_OEM_2 = 0xBF, VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB, VK_OEM_5 = 0xDC, VK_OEM_6 = 0xDD, VK_OEM_7 = 0xDE,
};

// Segoe Fluent Icons.
constexpr const wchar_t* kIconUp = L"";
constexpr const wchar_t* kIconDown = L"";
constexpr const wchar_t* kIconLeft = L"";
constexpr const wchar_t* kIconRight = L"";

constexpr float kFunctionRowH = 0.8f;
constexpr float kRowTop[] = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f};

struct RowBuilder {
    std::vector<KeyDef>& keys;
    float y, h;
    float x = 0;
    RowBuilder& add(uint16_t vk, float w = 1, const wchar_t* label = nullptr, KeyKind kind = KeyKind::Normal) {
        keys.push_back({vk, x, y, w, h, label, nullptr, kind});
        x += w;
        return *this;
    }
    RowBuilder& icon(uint16_t vk, const wchar_t* glyph, KeyKind kind = KeyKind::Normal) {
        keys.push_back({vk, x, y, 1, h, nullptr, glyph, kind});
        x += 1;
        return *this;
    }
    RowBuilder& chars(std::initializer_list<uint16_t> vks) {
        for (const uint16_t vk : vks) add(vk);
        return *this;
    }
};

std::vector<KeyDef> build() {
    std::vector<KeyDef> k;
    static const wchar_t* const kF[] = {L"F1", L"F2", L"F3", L"F4", L"F5", L"F6", L"F7", L"F8", L"F9", L"F10", L"F11", L"F12"};

    RowBuilder r0{k, kRowTop[0], kFunctionRowH};
    r0.add(VK_ESCAPE, 1, L"Esc");
    for (int i = 0; i < 12; ++i) r0.add(static_cast<uint16_t>(VK_F1 + i), 1, kF[i]);
    r0.add(VK_SNAPSHOT, 1, L"PrtSc").add(VK_DELETE, 1, L"Del").add(0, 1, L"Hide", KeyKind::Hide);

    RowBuilder r1{k, kRowTop[1], 1};
    r1.chars({VK_OEM_3, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', VK_OEM_MINUS, VK_OEM_PLUS})
        .add(VK_BACK, 2, L"Backspace")
        .add(VK_HOME, 1, L"Home");

    RowBuilder r2{k, kRowTop[2], 1};
    r2.add(VK_TAB, 1.5f, L"Tab")
        .chars({'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', VK_OEM_4, VK_OEM_6})
        .add(VK_OEM_5, 1.5f)
        .add(VK_PRIOR, 1, L"PgUp");

    RowBuilder r3{k, kRowTop[3], 1};
    r3.add(VK_CAPITAL, 1.75f, L"Caps", KeyKind::Toggle)
        .chars({'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', VK_OEM_1, VK_OEM_7})
        .add(VK_RETURN, 2.25f, L"Enter")
        .add(VK_NEXT, 1, L"PgDn");

    RowBuilder r4{k, kRowTop[4], 1};
    r4.add(VK_LSHIFT, 2.25f, L"Shift", KeyKind::Modifier)
        .chars({'Z', 'X', 'C', 'V', 'B', 'N', 'M', VK_OEM_COMMA, VK_OEM_PERIOD, VK_OEM_2})
        .add(VK_RSHIFT, 1.75f, L"Shift", KeyKind::Modifier)
        .icon(VK_UP, kIconUp)
        .add(VK_END, 1, L"End");

    RowBuilder r5{k, kRowTop[5], 1};
    r5.add(VK_LCONTROL, 1.25f, L"Ctrl", KeyKind::Modifier)
        .add(VK_LWIN, 1.25f, L"Win", KeyKind::Modifier)
        .add(VK_LMENU, 1.25f, L"Alt", KeyKind::Modifier)
        .add(0, 1, L"Lang", KeyKind::Language)  // drawn as the current language, e.g. "ENG"
        .add(VK_SPACE, 5.25f, L"")
        .add(VK_RMENU, 1, L"Alt", KeyKind::Modifier)
        .add(VK_APPS, 1, L"Menu")
        .add(VK_RCONTROL, 1, L"Ctrl", KeyKind::Modifier)
        .icon(VK_LEFT, kIconLeft)
        .icon(VK_DOWN, kIconDown)
        .icon(VK_RIGHT, kIconRight);
    return k;
}
}  // namespace

const std::vector<KeyDef>& keyboardKeys() {
    static const std::vector<KeyDef> keys = build();
    return keys;
}

int keyAt(float x, float y) {
    const auto& keys = keyboardKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        const KeyDef& k = keys[i];
        // The function row is shorter: its cells reach down to the next row so there's no dead gap.
        const float bottom = k.y == 0.0f ? 1.0f : k.y + k.h;
        if (x >= k.x && x < k.x + k.w && y >= k.y && y < bottom) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace pd
