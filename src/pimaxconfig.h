#pragma once

// Pimax EVO's config keys and rules, mirrored from its UI code (resources\plugins\evo.asar), so the overlay
// reads and writes settings and profiles the way EVO does. Pure data and helpers: unit tested.

#include <string>
#include <string_view>
#include <vector>

namespace pd::pimax {

// How a key is read and written (EVO's "keyType").
enum class Scope {
    Int,                // PiService_Get/SetIntConfig
    Float,              // PiService_Get/SetFloatConfig
    String,             // PiService_Get/SetStringConfig
    GlobalAppInt,       // PiService_Get/SetAppIntConfig("global", ...)
    GlobalAppFloat,     // PiService_Get/SetAppFloatConfig("global", ...)
    GlobalAppVector3,   // PiService_Get/SetAppVector3FloatConfig("global", ...)
};

// The kind of a value in a profile's JSON, for keys EVO has no fixed type for.
enum class ValueKind { Integer, Real, String, Vector3 };

// EVO's fixed type for the key if it has one, else inferred from the value like EVO does.
Scope scopeFor(std::string_view key, ValueKind kind);

// Keys EVO writes when it applies a profile: those belonging to one of its profile items.
bool isProfileKey(std::string_view key);
// Never applied from a profile (refresh rate timings, recline mode).
bool isSkippedOnApply(std::string_view key);
// Skipped when the profile was made for another headset (refresh rate and FOV).
bool isHeadsetSpecific(std::string_view key);
// EVO applies display timing last.
int applyOrder(std::string_view key);

// Keys.
inline constexpr const char* kBrightness = "piplay_screen_brightness";               // Int, 0..100
inline constexpr const char* kLocalDimming = "piplay_local_dimming_level";           // Float, 0..1
inline constexpr const char* kSupportLocalDimming = "piplay_support_local_dimming";  // Int, >0 = supported
inline constexpr const char* kLocalDimmingTrialStatus = "piplay_equity_local_dimming_trail_status";  // 0 trial, 2 expired
inline constexpr const char* kLocalDimmingTrialTimer = "piplay_equity_local_dimming_trail_timer";    // seconds or epoch
inline constexpr const char* kRenderLevel = "piplay_display_quality_level";        // -1 auto, 0..2 presets, 3 custom
inline constexpr const char* kRenderRate = "runtime_pixels_per_display_pixel_rate";
inline constexpr const char* kQuadViewsOn = "runtime_enable_openxr_quadviews_fr";
inline constexpr const char* kQuadViewsLevel = "runtime_quadviews_rendering_level";  // -1 off
inline constexpr const char* kSupportQuadViews = "piplay_support_quadviews";
inline constexpr const char* kCenterOn = "runtime_enable_foveated_rendering";
inline constexpr const char* kCenterLevel = "runtime_foveated_rendering_level";
inline constexpr const char* kSupportCenter = "piplay_support_center_priority_rendering";
inline constexpr const char* kSmartSmoothing = "runtime_dbg_asw_enable";
inline constexpr const char* kSmartSmoothingAvailable = "runtime_asw_available";
inline constexpr const char* kFrameRateDivide = "runtime_dbg_force_framerate_divide_by";  // 1 off, 2 half rate
inline constexpr const char* kFovCropping = "piplay_fov_view_cropping_enable";
inline constexpr const char* kFovLevel = "runtime_fov_level";
inline constexpr const char* kSupportLargeFov = "piplay_support_lens_separation_level";
inline constexpr const char* kLargeFov = "runtime_lens_separation_level";
inline constexpr const char* kDefaultProfileId = "default";

// Options as EVO shows them.
struct Option {
    int value;
    const wchar_t* label;
};
const std::vector<Option>& quadViewsOptions();       // Off, Performance, Balanced, Quality, Extreme
const std::vector<Option>& centerRenderingOptions(); // Off, Performance, Balanced, Quality
const std::vector<Option>& renderPresetOptions();    // Auto, Performance, Balanced, Quality, Custom (per game)
// Render scale of a preset level (0..2), or 0 if the level has none.
float renderPresetRate(int level);
constexpr int kQuadViewsCustom = 5;  // set in EVO (custom areas); shown, not offered
constexpr int kRenderCustom = 3;

// Profile name rules (EVO: required, unique, at most 50 profiles).
enum class NameError { None, Required, Exists, Limit };
constexpr size_t kMaxProfiles = 50;
NameError validateProfileName(const std::wstring& name, const std::vector<std::wstring>& existingTitles);
const wchar_t* nameErrorText(NameError error);
std::wstring trimName(const std::wstring& name);

// The default profile's title is a placeholder EVO translates.
std::wstring displayTitle(const std::string& id, const std::wstring& title);

bool sameNumber(double a, double b);

}  // namespace pd::pimax
