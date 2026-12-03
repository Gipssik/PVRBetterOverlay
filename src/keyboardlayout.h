#pragma once

// The virtual keyboard's keys: a 75% layout, 16 units wide and 6 rows tall (the function row is
// shorter). Pure data and hit testing, so it can be unit tested; KeyboardPanel draws it and
// KeyInjector sends the keys to Windows.

#include <cstdint>
#include <vector>

namespace pd {

enum class KeyKind : uint8_t {
    Normal,    // repeats while held by a trigger
    Modifier,  // Shift / Ctrl / Alt / Win: never repeats
    Toggle,    // Caps Lock: never repeats
    Hide,      // closes the keyboard; not sent to Windows
    Language,  // switches to the next input language (Win+Space); shows the current one
};

struct KeyDef {
    uint16_t vk = 0;               // Windows virtual-key code
    float x = 0, y = 0, w = 1, h = 1;  // in key units
    const wchar_t* label = nullptr;    // fixed label; null = the character the key types (from the Windows layout)
    const wchar_t* icon = nullptr;     // Segoe Fluent Icons glyph instead of a label
    KeyKind kind = KeyKind::Normal;
};

constexpr float kKeyboardUnitsW = 16.0f;
constexpr float kKeyboardUnitsH = 6.0f;

const std::vector<KeyDef>& keyboardKeys();

// Index of the key under (x, y) in key units, or -1.
int keyAt(float x, float y);

}  // namespace pd
