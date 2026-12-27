#include <cstdio>

#include "inputcode.h"
#include "settings.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static InputCode key(uint16_t vk, uint8_t mods) {
    InputCode c;
    c.kind = InputCode::Kind::Key;
    c.code = vk;
    c.mods = mods;
    return c;
}

static InputCode wheel(uint16_t button, const wchar_t* name) {
    InputCode c;
    c.kind = InputCode::Kind::Joystick;
    c.code = button;
    c.instance = {0x12345678, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}};
    c.product = {0x0004346E, 0x0000, 0x0000, {0, 0, 0x50, 0x49, 0x44, 0x56, 0x49, 0x44}};
    c.deviceName = name;
    return c;
}

static void roundTrips() {
    const InputCode codes[] = {key(VK_F9, InputCode::kCtrl | InputCode::kAlt), key('W', InputCode::kShift), key(VK_F13, 0),
                               wheel(11, L"MOZA R5 Base"), wheel(InputCode::kHatBase + 2, L"Odd: name: with colons")};
    for (const auto& c : codes) {
        const std::wstring text = serializeInput(c);
        CHECK(!text.empty());
        CHECK(parseInput(text) == c);
    }
    InputCode pad;
    pad.kind = InputCode::Kind::Gamepad;
    pad.code = InputCode::kRightTrigger;
    CHECK(parseInput(serializeInput(pad)) == pad);
    CHECK(serializeInput(InputCode{}).empty());
}

static void rejectsGarbage() {
    for (const wchar_t* text : {L"", L"key", L"key:0:0", L"key:300:0", L"key:65:99", L"key:x:1", L"pad:10", L"pad:99",
                                L"joy:{bad}:{bad}:1:x", L"joy:1:2", L"mouse:1"}) {
        CHECK(parseInput(text).empty());
    }
}

static void describes() {
    CHECK(describeInput(key(VK_F9, InputCode::kCtrl | InputCode::kAlt)) == L"Ctrl+Alt+F9");
    CHECK(describeInput(key('W', InputCode::kShift | InputCode::kWin)) == L"Shift+Win+W");
    CHECK(describeInput(wheel(11, L"MOZA R5 Base")) == L"MOZA R5 Base: Button 12");
    CHECK(describeInput(wheel(InputCode::kHatBase + 5, L"Box")) == L"Box: Hat 2 right");
    InputCode pad;
    pad.kind = InputCode::Kind::Gamepad;
    pad.code = 12;
    CHECK(describeInput(pad) == L"Xbox: A");
}

static void matching() {
    InputCode a = wheel(3, L"A"), b = wheel(3, L"renamed");
    CHECK(a.sameAs(b));  // the name doesn't matter
    b.instance.Data1 = 1;
    CHECK(!a.sameAs(b));  // another device of the same model
    CHECK(!key('A', 0).sameAs(key('A', InputCode::kCtrl)));
    CHECK(key('A', InputCode::kCtrl).sameAs(key('A', InputCode::kCtrl)));
}

// Plugins' shortcuts survive settings.ini, next to our own; cleared ones leave it.
static void pluginShortcuts() {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    const std::wstring path = std::wstring(dir) + L"pvrbo-settings-test-" + std::to_wstring(GetCurrentProcessId()) + L".ini";
    pd::Settings s;
    s.shortcuts[1][0] = key(VK_F12, 0);
    s.pluginShortcuts["builtin.simracing/game_recenter"][1] = wheel(18, L"Wheel = 5");
    s.pluginShortcuts["example.map/zoom_alt"][0] = key('Z', InputCode::kCtrl);
    s.pluginShortcuts["example.map/empty"];
    s.save(path);
    pd::Settings t = pd::Settings::load(path);
    CHECK(t.shortcuts[1][0] == s.shortcuts[1][0]);
    CHECK(t.pluginShortcuts.size() == 2);
    CHECK(t.pluginShortcuts["builtin.simracing/game_recenter"] == s.pluginShortcuts["builtin.simracing/game_recenter"]);
    CHECK(t.pluginShortcuts["example.map/zoom_alt"] == s.pluginShortcuts["example.map/zoom_alt"]);
    t.pluginShortcuts.clear();
    t.save(path);
    CHECK(pd::Settings::load(path).pluginShortcuts.empty());
    DeleteFileW(path.c_str());
}

int main() {
    pluginShortcuts();
    roundTrips();
    rejectsGarbage();
    describes();
    matching();
    if (g_failures == 0) std::printf("inputcode_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
