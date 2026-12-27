#include "keyinjector.h"

#include <windows.h>

#include "keyboardlayout.h"
#include "log.h"

namespace pd {

namespace {
constexpr double kRepeatDelay = 0.5;      // Windows' default typematic delay is 250-1000 ms
constexpr double kRepeatInterval = 1.0 / 30;

bool repeats(const KeyDef& k) { return k.kind == KeyKind::Normal; }
}  // namespace

KeyInjector::KeyInjector() {
    m_down.assign(keyboardKeys().size(), false);
    m_latched.assign(keyboardKeys().size(), false);
}

KeyInjector::~KeyInjector() { releaseAll(); }

namespace {
INPUT keyInput(uint16_t vk, bool down) {
    // Scan code too: games reading raw input / DirectInput look at it rather than the virtual key.
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.dwExtraInfo = 0x5056424F;  // ID to identify the virtual keyboard
    in.ki.wVk = vk;
    in.ki.wScan = static_cast<WORD>(scan & 0xFF);
    in.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | ((scan & 0xFF00) == 0xE000 ? KEYEVENTF_EXTENDEDKEY : 0);
    return in;
}

void sendInputs(INPUT* in, UINT count) {
    if (SendInput(count, in, sizeof *in) != count) LOG("keyboard: SendInput failed (%lu)", GetLastError());
}
}  // namespace

void KeyInjector::send(int key, bool down) {
    const KeyDef& k = keyboardKeys()[key];
    if (k.kind == KeyKind::Hide || k.kind == KeyKind::Language || k.vk == 0) return;
    if (m_sink) {
        if (down) m_sink(k.vk);
        return;
    }
    INPUT in = keyInput(k.vk, down);
    sendInputs(&in, 1);
}

void KeyInjector::switchLanguage() {
    // Win+Space is Windows' own "next input language" and works in every kind of window (posting
    // WM_INPUTLANGCHANGEREQUEST doesn't reach console or UWP windows). Leave Win alone if it's held.
    bool win = false;
    const auto& keys = keyboardKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        if (m_down[i] && keys[i].vk == VK_LWIN) win = true;
    }
    INPUT in[4];
    UINT n = 0;
    if (!win) in[n++] = keyInput(VK_LWIN, true);
    in[n++] = keyInput(VK_SPACE, true);
    in[n++] = keyInput(VK_SPACE, false);
    if (!win) in[n++] = keyInput(VK_LWIN, false);
    sendInputs(in, n);
    LOG("keyboard: next input language");
}

bool KeyInjector::releaseHand(int hand, int overKey, double now) {
    const int held = m_hand[hand];
    const auto& keys = keyboardKeys();
    const bool slide = held >= 0 && overKey >= 0 && overKey != held && keys[held].kind == KeyKind::Modifier &&
                       keys[overKey].kind == KeyKind::Normal && !m_down[overKey];
    if (slide) {
        // Typed while the modifier is still down; sync() below then lets go of the modifier.
        send(overKey, true);
        send(overKey, false);
    }
    setHandKey(hand, -1, now);
    return slide;
}

void KeyInjector::sync() {
    for (size_t i = 0; i < m_down.size(); ++i) {
        const int key = static_cast<int>(i);
        const bool want = m_latched[i] || m_hand[0] == key || m_hand[1] == key;
        if (want == m_down[i]) continue;
        m_down[i] = want;
        send(key, want);
    }
}

void KeyInjector::setHandKey(int hand, int key, double now) {
    if (key == m_hand[hand]) return;
    if (key >= 0 && m_latched[key]) {
        // Pressing a latched key lets go of it instead.
        m_latched[key] = false;
        key = -1;
    }
    m_hand[hand] = key;
    sync();
    if (key >= 0 && repeats(keyboardKeys()[key])) {
        m_repeatKey = key;
        m_repeatAt = now + kRepeatDelay;
    } else if (m_repeatKey >= 0 && m_hand[0] != m_repeatKey && m_hand[1] != m_repeatKey) {
        m_repeatKey = -1;
    }
}

void KeyInjector::toggleLatch(int key) {
    if (key < 0 || key >= static_cast<int>(m_latched.size())) return;
    if (keyboardKeys()[key].kind == KeyKind::Hide || keyboardKeys()[key].kind == KeyKind::Language) return;
    m_latched[key] = !m_latched[key];
    if (!m_latched[key]) {
        // A latched key that a trigger also holds goes up with the latch: "press again to let go".
        for (int& h : m_hand) {
            if (h == key) h = -1;
        }
    }
    if (m_repeatKey == key) m_repeatKey = -1;  // latched keys don't repeat
    sync();
}

void KeyInjector::replaceText(size_t length, std::wstring_view text) {
    std::vector<INPUT> in;
    in.reserve((length + text.size()) * 2);
    for (size_t i = 0; i < length; ++i) {
        in.push_back(keyInput(VK_BACK, true));
        in.push_back(keyInput(VK_BACK, false));
    }
    for (const wchar_t c : text) {
        INPUT i{};
        i.type = INPUT_KEYBOARD;
        i.ki.wScan = c;
        i.ki.dwFlags = KEYEVENTF_UNICODE;
        in.push_back(i);
        i.ki.dwFlags |= KEYEVENTF_KEYUP;
        in.push_back(i);
    }
    if (!in.empty()) sendInputs(in.data(), static_cast<UINT>(in.size()));
}

void KeyInjector::setCapture(Sink sink) {
    if (!sink && !m_sink) return;
    releaseAll();
    m_sink = std::move(sink);
    LOG("keyboard: %s", m_sink ? "typing into the overlay" : "typing into Windows");
}

bool KeyInjector::vkDown(uint16_t vk) const {
    const auto& keys = keyboardKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        if (m_down[i] && keys[i].vk == vk) return true;
    }
    return false;
}

bool KeyInjector::shiftDown() const {
    const auto& keys = keyboardKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        if (m_down[i] && (keys[i].vk == VK_LSHIFT || keys[i].vk == VK_RSHIFT)) return true;
    }
    return false;
}

bool KeyInjector::shortcutDown() const {
    return vkDown(VK_LCONTROL) || vkDown(VK_RCONTROL) || vkDown(VK_LMENU) || vkDown(VK_RMENU) || vkDown(VK_LWIN);
}

bool KeyInjector::anyHeld() const { return m_hand[0] >= 0 || m_hand[1] >= 0; }

void KeyInjector::update(double now) {
    if (m_repeatKey < 0) return;
    if ((m_hand[0] != m_repeatKey && m_hand[1] != m_repeatKey) || m_latched[m_repeatKey]) {
        m_repeatKey = -1;
        return;
    }
    if (now < m_repeatAt) return;
    send(m_repeatKey, true);  // repeated key-down without key-up, like a real keyboard
    m_repeatAt += kRepeatInterval;
    if (m_repeatAt < now) m_repeatAt = now + kRepeatInterval;  // after a stall, don't fire a burst
}

void KeyInjector::releaseAll() {
    m_hand[0] = m_hand[1] = -1;
    m_repeatKey = -1;
    bool any = false;
    for (size_t i = 0; i < m_latched.size(); ++i) {
        any = any || m_latched[i] || m_down[i];
        m_latched[i] = false;
    }
    sync();
    if (any) LOG("keyboard: released all keys");
}

}  // namespace pd
