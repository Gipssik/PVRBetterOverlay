#pragma once

// One physical input a shortcut can be bound to: a keyboard key (with modifiers), a button (or a hat direction)
// on a wheel, button box or joystick, or a button on an Xbox-style controller. Stored in settings.ini as text.

#include <windows.h>

#include <cstdint>
#include <string>

namespace pd {

struct InputCode {
    enum class Kind : uint8_t { None, Key, Joystick, Gamepad };
    static constexpr uint8_t kCtrl = 1, kAlt = 2, kShift = 4, kWin = 8;
    // Joystick: buttons are 0..127; hat (POV) directions follow as kHatBase + hat * 4 + (0 up, 1 right, 2 down, 3 left).
    static constexpr uint16_t kHatBase = 128;
    // Gamepad: XINPUT_GAMEPAD_* bit numbers 0..15, then the triggers.
    static constexpr uint16_t kLeftTrigger = 16, kRightTrigger = 17;

    Kind kind = Kind::None;
    uint16_t code = 0;  // Key: virtual key. Joystick: button / hat direction. Gamepad: button.
    uint8_t mods = 0;   // Key: kCtrl | kAlt | kShift | kWin held with it
    GUID instance{};    // Joystick: DirectInput instance (this device on this PC)
    GUID product{};     // Joystick: DirectInput product (the model), for when the instance changes
    std::wstring deviceName;  // Joystick: the device's name, to show while it isn't plugged in

    bool empty() const { return kind == Kind::None; }
    // Same input, ignoring how it was named. A joystick matches by instance, else by model.
    bool sameAs(const InputCode& other) const;
    bool operator==(const InputCode&) const = default;
};

// "Ctrl+Alt+F9", "Fanatec CSL DD: Button 12", "Xbox: A".
std::wstring describeInput(const InputCode& code);
// For settings.ini: "key:78:3", "joy:{instance}:{product}:12:Fanatec CSL DD", "pad:12"; empty for none.
std::wstring serializeInput(const InputCode& code);
InputCode parseInput(const std::wstring& text);

}  // namespace pd
