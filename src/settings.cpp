#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <cwchar>

namespace pd {

namespace {
constexpr const wchar_t* kSection = L"PVRBetterOverlay";
// "<plugin id>/<shortcut id>/key" and ".../alt" = an input, like the shortcut_* keys.
constexpr const wchar_t* kPluginShortcuts = L"PluginShortcuts";

float readFloat(const std::wstring& path, const wchar_t* key, float fallback, float lo, float hi) {
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(kSection, key, L"", buf, 64, path.c_str());
    if (buf[0] == 0) {
        return fallback;
    }
    wchar_t* end = nullptr;
    const float v = std::wcstof(buf, &end);
    return end == buf ? fallback : std::clamp(v, lo, hi);
}

bool readBool(const std::wstring& path, const wchar_t* key, bool fallback) {
    return GetPrivateProfileIntW(kSection, key, fallback ? 1 : 0, path.c_str()) != 0;
}

void writeFloat(const std::wstring& path, const wchar_t* key, float v) {
    wchar_t buf[64];
    swprintf(buf, 64, L"%.3f", v);
    WritePrivateProfileStringW(kSection, key, buf, path.c_str());
}

void writeBool(const std::wstring& path, const wchar_t* key, bool v) {
    WritePrivateProfileStringW(kSection, key, v ? L"1" : L"0", path.c_str());
}

std::wstring readString(const std::wstring& path, const wchar_t* key) {
    wchar_t buf[512] = {};
    GetPrivateProfileStringW(kSection, key, L"", buf, 512, path.c_str());
    return buf;
}

void writeString(const std::wstring& path, const wchar_t* key, const std::wstring& v) {
    // Empty removes the key, so the file only lists a restore target while there is one.
    WritePrivateProfileStringW(kSection, key, v.empty() ? nullptr : v.c_str(), path.c_str());
}

// settings.ini keys of the shortcuts, in Shortcut order; the alternative adds "_alt".
const wchar_t* kShortcutKeys[kShortcutCount] = {L"shortcut_toggle_overlay", L"shortcut_recenter", L"shortcut_hands_free",
                                                L"shortcut_widgets",        L"shortcut_pinned_windows", L"shortcut_passthrough",
                                                L"shortcut_theater",        L"shortcut_screenshot",  L"shortcut_record"};

const wchar_t* kRestoreKeys[2][3] = {
    {L"audio_restore_output_console", L"audio_restore_output_multimedia", L"audio_restore_output_communications"},
    {L"audio_restore_input_console", L"audio_restore_input_multimedia", L"audio_restore_input_communications"},
};
}  // namespace

const wchar_t* shortcutLabel(Shortcut s) {
    switch (s) {
        case Shortcut::ToggleOverlay: return L"Show / hide overlay";
        case Shortcut::Recenter: return L"Recenter";
        case Shortcut::HandsFree: return L"Hands-free mode";
        case Shortcut::Widgets: return L"Show / hide widgets";
        case Shortcut::PinnedWindows: return L"Show / hide pinned windows";
        case Shortcut::Passthrough: return L"Passthrough";
        case Shortcut::Theater: return L"Theater mode";
        case Shortcut::Screenshot: return L"Screenshot";
        case Shortcut::Record: return L"Start / stop recording";
        case Shortcut::Count: break;
    }
    return L"";
}

Settings Settings::load(const std::wstring& path) {
    // Settings written under the project's former name move to the current section.
    constexpr const wchar_t* kLegacySection = L"PimaxDesk";
    wchar_t current[8] = {};
    if (GetPrivateProfileSectionW(kSection, current, 8, path.c_str()) == 0) {
        std::wstring legacy(32 * 1024, L'\0');
        const DWORD n = GetPrivateProfileSectionW(kLegacySection, legacy.data(), static_cast<DWORD>(legacy.size()), path.c_str());
        if (n > 0) {
            WritePrivateProfileSectionW(kSection, legacy.c_str(), path.c_str());
            WritePrivateProfileStringW(kLegacySection, nullptr, nullptr, path.c_str());
        }
    }

    Settings s;
    s.layout.primaryWidthM = readFloat(path, L"primary_width_m", s.layout.primaryWidthM, 0.2f, 8.0f);
    s.layout.distanceM = readFloat(path, L"distance_m", s.layout.distanceM, 0.3f, 6.0f);
    s.layout.verticalOffsetM = readFloat(path, L"vertical_offset_m", s.layout.verticalOffsetM, -2.0f, 2.0f);
    s.layout.curved = readBool(path, L"curved", s.layout.curved);
    s.theaterWidthM = readFloat(path, L"theater_width_m", s.theaterWidthM, 0.5f, 12.0f);
    s.theaterDistanceM = readFloat(path, L"theater_distance_m", s.theaterDistanceM, 0.5f, 8.0f);
    for (int r = 0; r < 3; ++r) {
        s.audioRestore.output[r] = readString(path, kRestoreKeys[0][r]);
        s.audioRestore.input[r] = readString(path, kRestoreKeys[1][r]);
    }
    s.srgb = readBool(path, L"srgb", s.srgb);
    s.environment = readBool(path, L"environment", s.environment);
    s.background = readString(path, L"background_image");
    s.backgroundOn = readBool(path, L"background_on", s.backgroundOn);
    if (const auto clock = readString(path, L"clock"); !clock.empty()) s.clock = clock;
    s.pointerPitchDeg = readFloat(path, L"pointer_pitch_deg", s.pointerPitchDeg, -90.0f, 90.0f);
    s.pointerSmoothing = readFloat(path, L"pointer_smoothing", s.pointerSmoothing, 0.0f, 0.95f);
    if (const auto type = readString(path, L"controller_type"); !type.empty()) s.controllerType = type;
    s.updateCheck = readBool(path, L"update_check", s.updateCheck);
    s.updateSkipped = readString(path, L"update_skipped");
    for (size_t i = 0; i < kShortcutCount; ++i) {
        s.shortcuts[i][0] = parseInput(readString(path, kShortcutKeys[i]));
        if (s.shortcuts[i][0].kind != InputCode::Kind::Key) s.shortcuts[i][0] = {};  // the first column is the keyboard's
        s.shortcuts[i][1] = parseInput(readString(path, (std::wstring(kShortcutKeys[i]) + L"_alt").c_str()));
    }
    std::wstring section(32 * 1024, L'\0');
    section.resize(GetPrivateProfileSectionW(kPluginShortcuts, section.data(), static_cast<DWORD>(section.size()), path.c_str()));
    for (size_t at = 0; at < section.size() && section[at];) {
        const std::wstring line = section.c_str() + at;
        at += line.size() + 1;
        const size_t equals = line.find(L'='), slash = line.rfind(L'/', equals);
        if (equals == std::wstring::npos || slash == std::wstring::npos) continue;
        const InputCode code = parseInput(line.substr(equals + 1));
        const bool alt = line.compare(slash, equals - slash, L"/alt") == 0;
        if (code.empty() || (!alt && code.kind != InputCode::Kind::Key)) continue;
        std::string id;
        for (const wchar_t c : line.substr(0, slash)) id.push_back(static_cast<char>(c));  // ids are ASCII
        s.pluginShortcuts[id][alt ? 1 : 0] = code;
    }
    s.handsFree = readBool(path, L"hands_free", s.handsFree);
    s.swipeTyping = readBool(path, L"swipe_typing", s.swipeTyping);
    s.screensToView = readBool(path, L"screens_to_view", s.screensToView);
    s.autoRepair = readBool(path, L"auto_repair", s.autoRepair);
    return s;
}

void Settings::save(const std::wstring& path) const {
    writeFloat(path, L"primary_width_m", layout.primaryWidthM);
    writeFloat(path, L"distance_m", layout.distanceM);
    writeFloat(path, L"vertical_offset_m", layout.verticalOffsetM);
    writeBool(path, L"curved", layout.curved);
    writeFloat(path, L"theater_width_m", theaterWidthM);
    writeFloat(path, L"theater_distance_m", theaterDistanceM);
    for (int r = 0; r < 3; ++r) {
        writeString(path, kRestoreKeys[0][r], audioRestore.output[r]);
        writeString(path, kRestoreKeys[1][r], audioRestore.input[r]);
    }
    writeBool(path, L"srgb", srgb);
    writeBool(path, L"environment", environment);
    writeString(path, L"background_image", background);
    writeBool(path, L"background_on", backgroundOn);
    writeString(path, L"clock", clock);
    // Retired keys (recording settings are Pimax Play's now).
    for (const wchar_t* key : {L"floor_below_eyes_m", L"record_fps", L"record_bitrate_mbps", L"record_system_audio", L"record_mic"}) {
        WritePrivateProfileStringW(kSection, key, nullptr, path.c_str());
    }
    writeFloat(path, L"pointer_pitch_deg", pointerPitchDeg);
    writeFloat(path, L"pointer_smoothing", pointerSmoothing);
    writeString(path, L"controller_type", controllerType);
    writeBool(path, L"update_check", updateCheck);
    writeString(path, L"update_skipped", updateSkipped);
    for (size_t i = 0; i < kShortcutCount; ++i) {
        writeString(path, kShortcutKeys[i], serializeInput(shortcuts[i][0]));
        writeString(path, (std::wstring(kShortcutKeys[i]) + L"_alt").c_str(), serializeInput(shortcuts[i][1]));
    }
    std::wstring section;
    for (const auto& [id, codes] : pluginShortcuts) {
        for (int c = 0; c < 2; ++c) {
            if (codes[c].empty()) continue;
            section += std::wstring(id.begin(), id.end()) + (c == 0 ? L"/key=" : L"/alt=") + serializeInput(codes[c]);
            section.push_back(L'\0');
        }
    }
    section.push_back(L'\0');
    WritePrivateProfileStringW(kPluginShortcuts, nullptr, nullptr, path.c_str());
    if (section.size() > 1) WritePrivateProfileSectionW(kPluginShortcuts, section.c_str(), path.c_str());
    writeBool(path, L"hands_free", handsFree);
    writeBool(path, L"swipe_typing", swipeTyping);
    writeBool(path, L"screens_to_view", screensToView);
    writeBool(path, L"auto_repair", autoRepair);
}

}  // namespace pd
