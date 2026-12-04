#include "pimaxconfig.h"

#include <cmath>
#include <cwctype>
#include <unordered_map>

namespace pd::pimax {

namespace {
// EVO's fixed key types (UW in evo.asar).
const std::unordered_map<std::string_view, Scope>& fixedScopes() {
    static const std::unordered_map<std::string_view, Scope> m = [] {
        std::unordered_map<std::string_view, Scope> t;
        for (const char* k : {"display_timing_name", "pvr_recording_resolution", "recordingResolution"}) t[k] = Scope::String;
        for (const char* k : {"piplay_screen_brightness", "runtime_display_timing_selection", "runtime_dbg_hidden_area_enable",
                              "piplay_steamvr_use_native_fov", "runtime_enable_parallel_projection", "piplay_vr_mode",
                              "runtime_enable_pvr_home", "runtime_launcher_default_mode", "piplay_hmd_tracking_mode",
                              "runtime_enable_lighthouse_tracking", "piplay_indoor_light_frequency",
                              "runtime_standby_timeout_min", "pvr_mirror_eye_mode", "pvr_mirror_fps",
                              "pvr_replay_cache_duration", "mirrorEyeMode", "mirrorFps", "replayCacheDuration"}) {
            t[k] = Scope::Int;
        }
        for (const char* k : {"piplay_local_dimming_level", "runtime_lens_horizontal_offset_0", "runtime_lens_horizontal_offset_1",
                              "runtime_lens_vertical_offset_0", "runtime_lens_vertical_offset_1",
                              "runtime_controller_haptic_scale"}) {
            t[k] = Scope::Float;
        }
        for (const char* k : {"piplay_current_color_channel", "piplay_display_quality_level", "piplay_fov_view_cropping_enable",
                              "runtime_fov_level", "piplay_fov_custom_fine_type", "runtime_enable_openxr_quadviews_fr",
                              "runtime_quadviews_rendering_level", "piplay_quadviews_fine_type",
                              "runtime_quadviews_focus_transition_type", "runtime_quadviews_focus_blend_mode",
                              "runtime_enable_foveated_rendering", "runtime_foveated_rendering_level",
                              "runtime_gpu_upscaling_algorithm", "runtime_gpu_upscaling_preset_level", "runtime_dbg_asw_enable",
                              "runtime_dbg_force_framerate_divide_by", "runtime_lens_separation_level"}) {
            t[k] = Scope::GlobalAppInt;
        }
        for (const char* k : {"piplay_color_brightness_0", "piplay_color_brightness_1", "piplay_color_contrast_0",
                              "piplay_color_contrast_1", "runtime_pixels_per_display_pixel_rate",
                              "runtime_fov_custom_left_outer_percent", "runtime_fov_custom_left_inner_percent",
                              "runtime_fov_custom_left_upper_percent", "runtime_fov_custom_left_lower_percent",
                              "runtime_fov_custom_right_outer_percent", "runtime_fov_custom_right_inner_percent",
                              "runtime_fov_custom_right_upper_percent", "runtime_fov_custom_right_lower_percent",
                              "piplay_fov_custom_quick_horizontal_percent", "piplay_fov_custom_quick_vertical_percent",
                              "piplay_fov_custom_fine_top_to_center", "piplay_fov_custom_fine_bottom_to_center",
                              "piplay_fov_custom_fine_left_left_to_center", "piplay_fov_custom_fine_left_right_to_center",
                              "piplay_fov_custom_fine_right_left_to_center", "piplay_fov_custom_fine_right_right_to_center",
                              "runtime_quadviews_gaze_resolution_scale", "runtime_quadviews_periphery_resolution_scale",
                              "runtime_quadviews_vertical_focus_offset", "runtime_quadviews_focus_blend_area",
                              "runtime_quadviews_focus_transition_opacity_percent", "runtime_quadviews_fine_fov_left_left",
                              "runtime_quadviews_fine_fov_left_right", "runtime_quadviews_fine_fov_left_up",
                              "runtime_quadviews_fine_fov_left_down", "runtime_quadviews_fine_fov_right_left",
                              "runtime_quadviews_fine_fov_right_right", "runtime_quadviews_fine_fov_right_up",
                              "runtime_quadviews_fine_fov_right_down", "piplay_quadviews_quick_horizontal_gaze_fov_scale",
                              "piplay_quadviews_quick_vertical_gaze_fov_scale", "piplay_quadviews_fine_fov_top_to_center",
                              "piplay_quadviews_fine_fov_bottom_to_center", "piplay_quadviews_fine_fov_left_left_to_center",
                              "piplay_quadviews_fine_fov_left_right_to_center",
                              "piplay_quadviews_fine_fov_right_left_to_center",
                              "piplay_quadviews_fine_fov_right_right_to_center", "runtime_gpu_upscaling_scaling",
                              "runtime_gpu_upscaling_sharpness", "runtime_overlay_render_scale"}) {
            t[k] = Scope::GlobalAppFloat;
        }
        for (const char* k : {"runtime_color_brightness_0_rgb", "runtime_color_brightness_1_rgb", "runtime_color_contrast_0_rgb",
                              "runtime_color_contrast_1_rgb"}) {
            t[k] = Scope::GlobalAppVector3;
        }
        return t;
    }();
    return m;
}

bool startsWith(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }

bool isDisplayTiming(std::string_view key) {
    return key == "display_timing_name" || startsWith(key, "runtime_display_timing_");
}
}  // namespace

Scope scopeFor(std::string_view key, ValueKind kind) {
    const auto& m = fixedScopes();
    if (const auto it = m.find(key); it != m.end()) return it->second;
    switch (kind) {
        case ValueKind::Vector3: return Scope::GlobalAppVector3;
        case ValueKind::String: return Scope::String;
        case ValueKind::Integer: return Scope::Int;
        case ValueKind::Real: return Scope::Float;
    }
    return Scope::Float;
}

// Keys EVO applies from a profile: those of its profile items (tf in evo.asar). All but one have a fixed type;
// profiles also carry keys no item has (older clients' UI state), which EVO leaves alone.
bool isProfileKey(std::string_view key) { return fixedScopes().count(key) > 0 || key == "piplay_fov_level_count"; }

bool isSkippedOnApply(std::string_view key) {
    return isDisplayTiming(key) || key == "runtime_recline_mode" || key == "runtime_enable_recline_mode";
}

bool isHeadsetSpecific(std::string_view key) {
    return isDisplayTiming(key) || key.find("fov") != std::string_view::npos;
}

int applyOrder(std::string_view key) {
    if (key == "runtime_display_timing_selection") return 2;
    return isDisplayTiming(key) ? 1 : 0;
}

const std::vector<Option>& quadViewsOptions() {
    static const std::vector<Option> o{{-1, L"Off"}, {0, L"Performance"}, {1, L"Balanced"}, {2, L"Quality"}, {3, L"Extreme"}};
    return o;
}

const std::vector<Option>& centerRenderingOptions() {
    static const std::vector<Option> o{{-1, L"Off"}, {0, L"Performance"}, {1, L"Balanced"}, {2, L"Quality"}};
    return o;
}

const std::vector<Option>& renderPresetOptions() {
    static const std::vector<Option> o{{-1, L"Auto"}, {0, L"Performance"}, {1, L"Balanced"}, {2, L"Quality"}, {3, L"Custom"}};
    return o;
}

float renderPresetRate(int level) {
    switch (level) {
        case 0: return 0.5f;
        case 1: return 0.75f;
        case 2: return 1.0f;
        default: return 0.0f;
    }
}

std::wstring trimName(const std::wstring& name) {
    size_t a = 0, b = name.size();
    while (a < b && std::iswspace(name[a])) ++a;
    while (b > a && std::iswspace(name[b - 1])) --b;
    return name.substr(a, b - a);
}

NameError validateProfileName(const std::wstring& name, const std::vector<std::wstring>& existingTitles) {
    const std::wstring n = trimName(name);
    if (n.empty()) return NameError::Required;
    auto lower = [](std::wstring s) {
        for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
        return s;
    };
    const std::wstring ln = lower(n);
    for (const auto& t : existingTitles) {
        if (lower(trimName(t)) == ln) return NameError::Exists;
    }
    if (existingTitles.size() >= kMaxProfiles) return NameError::Limit;
    return NameError::None;
}

const wchar_t* nameErrorText(NameError error) {
    switch (error) {
        case NameError::Required: return L"Type a name for the profile.";
        case NameError::Exists: return L"A profile with this name already exists.";
        case NameError::Limit: return L"Pimax EVO allows up to 50 profiles.";
        case NameError::None: break;
    }
    return L"";
}

std::wstring displayTitle(const std::string& id, const std::wstring& title) {
    if (id == kDefaultProfileId && (title.empty() || title.find(L"${") != std::wstring::npos)) return L"Default";
    return title.empty() ? L"Untitled" : title;
}

bool sameNumber(double a, double b) { return std::fabs(a - b) < 1e-4; }

}  // namespace pd::pimax
