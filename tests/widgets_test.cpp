// Presets (JSON round trip, bad input), plugin manifests, and the shared-memory frame handoff between a
// plugin and the host.

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <winrt/base.h>

#include "pvrbo_plugin.h"
#include "widgets/pluginhost.h"
#include "sim/lmurest.h"
#include "widgets/presets.h"

using namespace pd;
using namespace pd::widgets;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static bool approx(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) < eps; }

static void testPresetRoundTrip() {
    Preset p;
    p.name = L"GT3 «night»";
    p.style = Style::Large;
    p.transparent = true;
    p.gazeDim = true;
    p.settings["units"] = 1;
    p.game = L"le mans ultimate.exe";
    Placement& d = p.widgets["builtin.simracing/delta"];
    d.enabled = true;
    d.anchor = Anchor::Head;
    d.placed = true;
    d.pose.position = {0.1f, -0.2f, -0.8f};
    d.pose.orientation = quatFromYaw(0.3f);
    d.widthM = 0.31f;
    d.opacity = 2;
    d.locked = true;
    d.options["scale"] = 2;
    d.style = Style::Detailed;  // its own theme
    p.widgets["example.clock/clock"].enabled = false;

    Preset q;
    CHECK(presetFromJson(presetToJson(p), q));
    CHECK(q.name == p.name);
    CHECK(q.style == Style::Large && q.transparent);
    CHECK(q.gazeDim);
    CHECK(q.settings.size() == 1 && q.settings.at("units") == 1);
    CHECK(q.game == p.game);
    CHECK(q.widgets.size() == 2);
    const Placement& e = q.widgets["builtin.simracing/delta"];
    CHECK(e.enabled && e.anchor == Anchor::Head && e.placed && e.locked);
    CHECK(approx(e.pose.position.x, 0.1f) && approx(e.pose.position.y, -0.2f) && approx(e.pose.position.z, -0.8f));
    CHECK(approx(e.pose.orientation.y, d.pose.orientation.y) && approx(e.pose.orientation.w, d.pose.orientation.w));
    CHECK(approx(e.widthM, 0.31f));
    CHECK(e.opacity == 2);
    CHECK(e.options.at("scale") == 2);
    CHECK(e.style == Style::Detailed && q.styleOf(e) == Style::Detailed);
    CHECK(!q.widgets["example.clock/clock"].style && q.styleOf(q.widgets["example.clock/clock"]) == Style::Large);
    CHECK(!q.widgets["example.clock/clock"].enabled);
    CHECK(!q.widgets["example.clock/clock"].placed);
}

static void testPresetBadInput() {
    Preset p;
    CHECK(!presetFromJson("", p));
    CHECK(!presetFromJson("{not json", p));
    CHECK(!presetFromJson("[1, 2]", p));
    // Wrong types and nonsense values fall back to defaults instead of failing.
    CHECK(presetFromJson(R"({"name": 5, "style": "neon", "widgets": {"a/b": {"enabled": "yes", "position": [1, 2],
        "orientation": [0, 0, 0, 0], "opacity": 0.6, "style": "neon", "width": 99}, "c/d": 3}})",
                         p));
    CHECK(!p.widgets["a/b"].style);  // an unknown theme: as the preset
    CHECK(p.name.empty());
    CHECK(p.style == Style::Standard && !p.transparent);
    // Looks from before the themes went by density map onto the theme that kept their look.
    Preset old;
    CHECK(presetFromJson(R"({"name": "Old", "style": "hologram"})", old) && old.style == Style::Large);
    CHECK(presetFromJson(R"({"name": "Old", "style": "glass"})", old) && old.style == Style::Standard);
    CHECK(presetFromJson(R"({"name": "Old", "style": "broadcast"})", old) && old.style == Style::Detailed && !old.transparent);
    CHECK(presetFromJson(R"({"name": "Old", "style": "float"})", old) && old.style == Style::Standard && old.transparent);
    // ...while "minimal" in a new preset is the new Minimal theme.
    CHECK(presetFromJson(R"({"format": 2, "name": "New", "style": "minimal"})", old) && old.style == Style::Minimal);
    CHECK(presetFromJson(R"({"name": "Old", "style": "minimal"})", old) && old.style == Style::Standard);
    CHECK(p.widgets.size() == 1);
    const Placement& w = p.widgets["a/b"];
    CHECK(!w.enabled);
    CHECK(!w.placed);       // bad position / zero quaternion: not placed
    CHECK(w.opacity == 2);  // 0.6 -> nearest choice, 70%
    // A non-normalized quaternion is normalized; the width is clamped.
    CHECK(presetFromJson(
        R"({"positions": "recentered", "widgets": {"a/b": {"position": [0, 0, -1], "orientation": [0, 0, 0, 2], "width": 99}}})",
        p));
    CHECK(p.widgets["a/b"].placed && approx(p.widgets["a/b"].pose.orientation.w, 1) && approx(p.widgets["a/b"].widthM, 2.0f));
    // Older presets kept in-place positions in raw tracking space: those go back to their default spots, keeping
    // their size; head widgets keep theirs.
    CHECK(presetFromJson(R"({"widgets": {"a/b": {"position": [0, 0, -1], "orientation": [0, 0, 0, 1], "width": 0.3},
        "c/d": {"anchor": "head", "position": [0, 0, -1], "orientation": [0, 0, 0, 1]}}})",
                         p));
    CHECK(!p.widgets["a/b"].placed && approx(p.widgets["a/b"].widthM, 0.3f));
    CHECK(p.widgets["c/d"].placed && p.widgets["c/d"].widthM == 0);
    // A widget in the game's cockpit survives saving and loading.
    p.widgets["a/b"].anchor = Anchor::Game;
    p.widgets["a/b"].placed = true;
    Preset q;
    CHECK(presetFromJson(presetToJson(p), q));
    CHECK(q.widgets["a/b"].anchor == Anchor::Game && q.widgets["a/b"].placed && q.widgets["c/d"].anchor == Anchor::Head);
}

static void testPresetFileName() {
    CHECK(presetFileName(L"GT3 night") == L"GT3 night.json");
    CHECK(presetFileName(L"a/b\\c:d*e?") == L"a_b_c_d_e_.json");
    CHECK(presetFileName(L"trailing. ") == L"trailing.json");
    CHECK(presetFileName(L"") == L"preset.json");
}

static void testState() {
    WidgetState s;
    s.activePresets["builtin.simracing"] = L"Rain";
    s.activePresets["builtin.system"] = L"Default";
    s.pluginsEnabled["builtin.simracing"] = false;
    s.pluginsEnabled["example.clock"] = true;
    WidgetState t;
    CHECK(stateFromJson(stateToJson(s), t));
    CHECK(t.activePresets.size() == 2 && t.activePresets["builtin.simracing"] == L"Rain");
    CHECK(t.pluginsEnabled.size() == 2 && !t.pluginsEnabled["builtin.simracing"] && t.pluginsEnabled["example.clock"]);
    // From before per-plugin presets: one active preset for all.
    CHECK(stateFromJson(R"({"activePreset": "Default", "plugins": {}})", t) && t.legacyActivePreset == L"Default" &&
          t.activePresets.empty());
}

static void testLegacySplit() {
    Preset old;
    CHECK(presetFromJson(R"({"name": "GT3", "style": "broadcast", "game": "lmu.exe", "widgets": {
        "builtin.simracing/delta": {"enabled": true}, "builtin.simracing/radar": {"enabled": false},
        "builtin.system/fps": {"enabled": true}, "nonsense": {"enabled": true}}})",
                         old));
    const auto parts = splitLegacyPreset(old);
    CHECK(parts.size() == 2);
    const Preset& racing = parts.at("builtin.simracing");
    CHECK(racing.name == L"GT3" && racing.style == Style::Detailed && racing.game == L"lmu.exe");
    CHECK(racing.widgets.size() == 2 && racing.widgets.at("delta").enabled && !racing.widgets.at("radar").enabled);
    CHECK(parts.at("builtin.system").widgets.at("fps").enabled);
}

static void testSettingsFile() {
    Preset p;
    p.name = L"Rain";
    p.style = Style::Detailed;
    p.settings["units"] = 1;
    p.widgets["map"].enabled = true;
    p.widgets["map"].options["zoom"] = 9;  // out of range: the default
    std::vector<OptionDef> settings{{"units", L"Units", {L"Metric", L"Imperial"}, 0}, {"names", L"Names", {L"Off", L"On"}, 1}};
    WidgetInfo map;
    map.id = "map";
    map.options = {{"zoom", L"Zoom", {L"Near", L"Far"}, 1}};
    const std::string json = pluginSettingsJson("example.map", p, settings, {map});
    CHECK(json.find(R"("theme":"detailed")") != std::string::npos);
    CHECK(json.find(R"("units":{"index":1,"value":"Imperial"})") != std::string::npos);
    CHECK(json.find(R"("names":{"index":1,"value":"On"})") != std::string::npos);
    CHECK(json.find(R"("zoom":{"index":1,"value":"Far"})") != std::string::npos);
}

static const char* kManifest = R"({
  "id": "test.frames", "name": "Frames", "version": "1.2", "author": "Tests", "protocol": 1,
  "run": {"exe": "cmd.exe", "args": ["/c", "exit"]},
  "widgets": [{"id": "w", "name": "W", "width": 32, "height": 16, "widthMeters": 0.2, "onlyWhileDriving": true}]
})";

static void testManifest() {
    PluginManifest m;
    std::wstring error;
    CHECK(parseManifest(kManifest, m, error));
    CHECK(m.id == "test.frames" && m.name == L"Frames" && m.version == L"1.2" && m.author == L"Tests");
    CHECK(m.exe == L"cmd.exe" && m.args.size() == 2);
    CHECK(m.widgets.size() == 1 && m.widgets[0].width == 32 && m.widgets[0].height == 16 && m.widgets[0].needsSim);
    CHECK(approx(m.widgets[0].defaultWidthM, 0.2f));

    auto fails = [](const char* json) {
        PluginManifest x;
        std::wstring e;
        const bool ok = parseManifest(json, x, e);
        return !ok && !e.empty();
    };
    CHECK(fails("nope"));
    CHECK(fails(R"({"id": "Bad Id!", "run": {"exe": "a.exe"}, "widgets": [{"id": "w", "width": 32, "height": 32}]})"));
    CHECK(fails(R"({"id": "builtin.x", "run": {"exe": "a.exe"}, "widgets": [{"id": "w", "width": 32, "height": 32}]})"));
    CHECK(fails(R"({"id": "ok", "widgets": [{"id": "w", "width": 32, "height": 32}]})"));                       // no exe
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"}, "widgets": []})"));                                     // no widgets
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"}, "widgets": [{"id": "w", "width": 8, "height": 32}]})"));  // too small
    CHECK(fails(R"({"id": "ok", "protocol": 2, "run": {"exe": "a.exe"}, "widgets": [{"id": "w", "width": 32, "height": 32}]})"));

    // Settings and widget options: choices the overlay shows.
    PluginManifest withSettings;
    CHECK(parseManifest(R"({"id": "ok", "run": {"exe": "a.exe"},
        "settings": [{"id": "units", "label": "Units", "choices": ["Metric", "Imperial"], "default": 1}],
        "widgets": [{"id": "w", "width": 32, "height": 32, "options": [{"id": "zoom", "choices": ["Near", "Mid", "Far"]}]}]})",
                        withSettings, error));
    CHECK(withSettings.settings.size() == 1 && withSettings.settings[0].label == L"Units" && withSettings.settings[0].defaultIndex == 1);
    CHECK(withSettings.widgets[0].options.size() == 1 && withSettings.widgets[0].options[0].label == L"zoom" &&
          withSettings.widgets[0].options[0].choices.size() == 3);
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"}, "settings": [{"id": "u", "choices": ["only one"]}],
        "widgets": [{"id": "w", "width": 32, "height": 32}]})"));
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"}, "settings": [{"id": "u", "choices": ["a", "b"]}, {"id": "u", "choices": ["a", "b"]}],
        "widgets": [{"id": "w", "width": 32, "height": 32}]})"));
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"}, "settings": "nope", "widgets": [{"id": "w", "width": 32, "height": 32}]})"));

    // Shortcuts the user can bind: in order, with a name.
    PluginManifest withShortcuts;
    CHECK(parseManifest(R"({"id": "ok", "run": {"exe": "a.exe"},
        "shortcuts": [{"id": "zoom", "name": "Zoom", "description": "Closer"}, {"id": "next"}],
        "widgets": [{"id": "w", "width": 32, "height": 32}]})", withShortcuts, error));
    CHECK(withShortcuts.shortcuts.size() == 2 && withShortcuts.shortcuts[0].name == L"Zoom" &&
          withShortcuts.shortcuts[0].description == L"Closer" && withShortcuts.shortcuts[1].name == L"next");
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"}, "shortcuts": [{"id": "a"}, {"id": "a"}],
        "widgets": [{"id": "w", "width": 32, "height": 32}]})"));
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"}, "shortcuts": ["a"], "widgets": [{"id": "w", "width": 32, "height": 32}]})"));
    CHECK(fails(R"({"id": "ok", "run": {"exe": "a.exe"},
        "shortcuts": [{"id": "a"}, {"id": "b"}, {"id": "c"}, {"id": "d"}, {"id": "e"}, {"id": "f"}, {"id": "g"}],
        "widgets": [{"id": "w", "width": 32, "height": 32}]})"));
}

static std::wstring makeTempPluginDir() {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring root = std::wstring(tmp) + L"pvrbo-widgets-test-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW((root + L"\\frames").c_str(), nullptr);
    writeTextFile(root + L"\\frames\\plugin.json", kManifest);
    CreateDirectoryW((root + L"\\broken").c_str(), nullptr);
    writeTextFile(root + L"\\broken\\plugin.json", "{");
    return root;
}

static void testFrames() {
    const std::wstring root = makeTempPluginDir();
    PluginHost host;
    host.scan(root);
    CHECK(host.plugins().size() == 1);  // the broken one is skipped
    CHECK(host.find("test.frames") != nullptr);
    host.setEnabled("test.frames", true);
    CHECK(host.status("test.frames") == PluginHost::Status::Running);

    // Play the plugin: open the section the host made and write frames into it.
    HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, L"Local\\PVRBetterOverlay.Plugin.test.frames.w");
    CHECK(mapping != nullptr);
    if (!mapping) return;
    auto* h = static_cast<PvrboFrameHeader*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
    CHECK(h && h->magic == PVRBO_MAGIC && h->version == 1 && h->width == 32 && h->height == 16 && h->stride == 128);
    auto* pixels = reinterpret_cast<uint8_t*>(h + 1);

    host.setFlags("test.frames", "w", PVRBO_SHOWN | PVRBO_EDITING);
    CHECK(h->host_flags == (PVRBO_SHOWN | PVRBO_EDITING));

    // Presses of the plugin's shortcuts are counted, each on its own.
    host.shortcutPressed("test.frames", 1);
    host.shortcutPressed("test.frames", 1);
    host.shortcutPressed("test.frames", 6);  // no such place
    CHECK(h->shortcut_presses[0] == 0 && h->shortcut_presses[1] == 2 && h->reserved[0] == 0);

    uint32_t seq = 0;
    std::vector<uint8_t> got;
    CHECK(!host.takeFrame("test.frames", "w", seq, got));  // nothing yet

    h->frame_seq = 1;  // writing
    std::memset(pixels, 0x7F, 32 * 16 * 4);
    CHECK(!host.takeFrame("test.frames", "w", seq, got));  // torn: not taken
    h->frame_seq = 2;  // complete
    CHECK(host.takeFrame("test.frames", "w", seq, got));
    CHECK(seq == 2 && got.size() == 32 * 16 * 4 && got[0] == 0x7F && got.back() == 0x7F);
    CHECK(!host.takeFrame("test.frames", "w", seq, got));  // same frame again: no

    h->frame_seq = 3;
    pixels[0] = 0x11;
    h->frame_seq = 4;
    CHECK(host.takeFrame("test.frames", "w", seq, got) && seq == 4 && got[0] == 0x11);

    // The plugin (cmd /c exit) quits at once: the host notices and schedules a restart.
    Sleep(500);
    host.tick(100.0);
    CHECK(host.status("test.frames") == PluginHost::Status::Crashed);

    UnmapViewOfFile(h);
    CloseHandle(mapping);
    host.setEnabled("test.frames", false);
    CHECK(host.status("test.frames") == PluginHost::Status::Off);

    std::wstring error;
    CHECK(host.remove("test.frames", error));
    CHECK(GetFileAttributesW((root + L"\\frames").c_str()) == INVALID_FILE_ATTRIBUTES);
    DeleteFileW((root + L"\\broken\\plugin.json").c_str());
    RemoveDirectoryW((root + L"\\broken").c_str());
    RemoveDirectoryW(root.c_str());
}

// Installing from a .zip (a plugin folder wrapped in one more folder, as GitHub's downloads are) and removing.
static void testInstallZip() {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring root = std::wstring(tmp) + L"pvrbo-install-test-" + std::to_wstring(GetCurrentProcessId());
    const std::wstring src = root + L"\\src", dest = root + L"\\plugins";
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(src.c_str(), nullptr);
    CreateDirectoryW((src + L"\\frames-1.2").c_str(), nullptr);
    writeTextFile(src + L"\\frames-1.2\\plugin.json", kManifest);
    writeTextFile(src + L"\\frames-1.2\\readme.txt", "hello");
    wchar_t sys[MAX_PATH] = {};
    GetSystemDirectoryW(sys, MAX_PATH);
    const std::wstring tar = std::wstring(sys) + L"\\tar.exe";
    std::wstring cmd = L"tar.exe -a -cf \"" + root + L"\\frames.zip\" -C \"" + src + L"\" frames-1.2";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    CHECK(CreateProcessW(tar.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
    WaitForSingleObject(pi.hProcess, 30000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    PluginHost host;
    std::wstring error;
    CHECK(host.install(root + L"\\frames.zip", dest, error) == "test.frames");
    CHECK(GetFileAttributesW((dest + L"\\test.frames\\readme.txt").c_str()) != INVALID_FILE_ATTRIBUTES);
    // Again: replaces the old copy.
    CHECK(host.install(root + L"\\frames.zip", dest, error) == "test.frames");
    // A folder works too, and a zip without a plugin.json doesn't.
    CHECK(host.install(src + L"\\frames-1.2", dest, error) == "test.frames");
    CHECK(host.install(root + L"\\nothing.zip", dest, error).empty() && !error.empty());
    host.scan(dest);
    CHECK(host.plugins().size() == 1);
    CHECK(host.remove("test.frames", error));
    CHECK(GetFileAttributesW((dest + L"\\test.frames").c_str()) == INVALID_FILE_ATTRIBUTES);

    DeleteFileW((root + L"\\frames.zip").c_str());
    DeleteFileW((src + L"\\frames-1.2\\plugin.json").c_str());
    DeleteFileW((src + L"\\frames-1.2\\readme.txt").c_str());
    RemoveDirectoryW((src + L"\\frames-1.2").c_str());
    RemoveDirectoryW(src.c_str());
    RemoveDirectoryW(dest.c_str());
    RemoveDirectoryW(root.c_str());
}

static void testRestDamage() {
    pd::sim::RestDamage d;
    CHECK(pd::sim::parseRepairAndRefuel(
        R"({"fuelInfo": {"maxVirtualEnergy": 1}, "wearables": {"body": {"aero": 0.25}, "brakes": [0.03, 0.03, 0.02, 0.02],
            "suspension": [0, 0.5, 1.5, 0.1]}})",
        d));
    CHECK(d.valid && std::fabs(d.aero - 0.25f) < 1e-4f);
    CHECK(d.suspension[1] == 0.5f && d.suspension[2] == 1.0f);  // clamped
    CHECK(!pd::sim::parseRepairAndRefuel(R"({"pitMenu": {}})", d) && !d.valid);
    CHECK(!pd::sim::parseRepairAndRefuel("not json", d));
}

int main() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    testRestDamage();
    testPresetRoundTrip();
    testPresetBadInput();
    testPresetFileName();
    testLegacySplit();
    testSettingsFile();
    testState();
    testManifest();
    testFrames();
    testInstallZip();
    if (g_failures == 0) std::printf("widgets_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
