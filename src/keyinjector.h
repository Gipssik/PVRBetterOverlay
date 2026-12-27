#pragma once

// Sends the virtual keyboard's keys to Windows (SendInput). A key is down while any of these holds it:
//   - a hand's trigger (pressed on the key, held until the trigger is released; repeats like a real key)
//   - a latch (stick click on the key; another click on it lets go)
// so shortcuts work two-handed (hold Ctrl with one trigger, press C with the other), by latching the
// modifiers first, or one-handed by sliding: trigger on Shift, move to a letter, let go.

#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace pd {

// Marks the virtual keyboard's key events (dwExtraInfo, "PVBO"), so the shortcuts can tell them from keys other
// programs send, e.g. a Stream Deck.
inline constexpr uint32_t kVirtualKeyboardTag = 0x5056424F;

class KeyInjector {
public:
    KeyInjector();
    ~KeyInjector();

    // The key a hand's trigger holds (-1 = none). Pressing a latched key with the trigger releases it.
    void setHandKey(int hand, int key, double now);
    int handKey(int hand) const { return m_hand[hand]; }
    // The trigger was let go over `overKey`. Normally that just releases the hand's key, but sliding off
    // a held modifier onto another key types that key with the modifier first (Shift -> "A" types one
    // capital, then Shift goes up). Returns true if it typed a key.
    bool releaseHand(int hand, int overKey, double now);
    void toggleLatch(int key);
    // Types text as characters, whatever the input language is.
    void typeText(std::wstring_view text) { replaceText(0, text); }
    // Backspace `length` times, then the text.
    void replaceText(size_t length, std::wstring_view text);
    // Next input language, as Win+Space does.
    void switchLanguage();

    // Typing into the overlay itself (a profile name): while a sink is set, key presses (and repeats) go to
    // it instead of Windows. Setting or clearing it lets go of every key first.
    using Sink = std::function<void(uint16_t vk)>;
    void setCapture(Sink sink);
    bool capturing() const { return static_cast<bool>(m_sink); }
    // Whether a key with this virtual-key code is down (held or latched).
    bool vkDown(uint16_t vk) const;

    bool isDown(int key) const { return key >= 0 && key < static_cast<int>(m_down.size()) && m_down[key]; }
    bool isLatched(int key) const { return key >= 0 && key < static_cast<int>(m_latched.size()) && m_latched[key]; }
    bool shiftDown() const;
    bool shortcutDown() const;  // Ctrl, Alt or Win: keys pressed now are a shortcut, not text
    bool anyHeld() const;

    // Key repeat for a trigger-held key.
    void update(double now);

    // Lets go of everything (keyboard closed, overlay hidden, exit), so no modifier stays stuck in Windows.
    void releaseAll();

private:
    void sync();
    void send(int key, bool down);

    Sink m_sink;
    std::vector<bool> m_down;     // what Windows was told
    std::vector<bool> m_latched;
    int m_hand[2] = {-1, -1};
    int m_repeatKey = -1;
    double m_repeatAt = 0;
};

}  // namespace pd
