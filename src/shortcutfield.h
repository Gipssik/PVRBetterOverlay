#pragma once

// A shortcut's row (its name and what each column is bound to) and one of its fields, the same in Settings >
// Shortcuts and on a plugin's Shortcuts tab.

#include <string>

#include "uisurface.h"

namespace pd {

struct ShortcutRow {
    std::wstring name;
    std::wstring keys[2];      // the keyboard, the alternative; empty = not set
    bool missing[2] = {};      // bound to a device that isn't plugged in
    std::wstring description;  // plugins' only
    bool operator==(const ShortcutRow&) const = default;
};

// The X at a set field's right end.
inline D2D1_RECT_F shortcutClear(const D2D1_RECT_F& field) {
    return {field.right - 62, field.top + 6, field.right - 6, field.bottom - 6};
}

struct ShortcutFieldLook {
    bool capturing = false;  // waiting for a key or button
    bool hover = false, pressed = false, clearHover = false, clearPressed = false;
};

void drawShortcutField(UiSurface& surface, const D2D1_RECT_F& field, const ShortcutRow& row, int column,
                       const ShortcutFieldLook& look, IDWriteTextFormat* text, IDWriteTextFormat* icon);

// "Keyboard" and "Alternative  key, wheel or gamepad" above the two columns.
void drawShortcutHeader(UiSurface& surface, const D2D1_RECT_F& keyboard, const D2D1_RECT_F& alternative, IDWriteTextFormat* format);

}  // namespace pd
