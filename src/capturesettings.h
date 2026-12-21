#pragma once

// Pimax Play's capture settings (its Capture page), which recordings and screenshots started from the overlay
// follow, and which Settings > Recording edits. They live in Play's own settings file,
// %APPDATA%\PimaxClient\config.json, under these keys (mirrored from Play's UI code, app.asar):
//
//   videoRes              "auto" | "1080p" | "1440p" | "2160p" (also "4K", "4K (2160P)" ...)
//   videoAspect           "original" | "16:9" | "21:9" | "9:16"
//   videoEyeMode          "left" | "right" | "both"
//   videoRecordFps        "30" | "60" (a string; "30FPS" too)
//   videoRecordBitrate    Mbps, 5..50
//   videoIncludeMicAudio  bool (default true)
//   videoRecordWatermark  bool ("Pimax EVO" burned into the video)
//   evoRecordStoragePath  folder (default Videos\PimaxEVO\Recordings)
//   screenshotViewport    "left" | "right" | "both"
//   screenshotFormat      "png" | "jpg"
//   evoScreenshotStoragePath  folder (default Videos\PimaxEVO\VRScreenshot)
//
// Play builds PimaxToolkit's command line from them like recordArguments() does. Pure code: unit tested.

#include <optional>
#include <string>
#include <string_view>

namespace pd {

struct CaptureSettings {
    std::wstring resolution = L"auto";  // auto, 1080p, 1440p, 2160p
    std::wstring aspect = L"original";  // original, 16:9, 21:9, 9:16
    std::wstring eye = L"right";        // left, right, both
    int fps = 60;                       // 30 or 60
    int bitrateMbps = 20;               // 5..50
    bool mic = true;
    bool watermark = false;
    std::wstring recordDir;             // empty: Play's default (Videos\PimaxEVO\Recordings)
    std::wstring screenshotEye = L"right";
    std::wstring screenshotFormat = L"png";  // png or jpg
    std::wstring screenshotDir;         // empty: Play's default (Videos\PimaxEVO\VRScreenshot)
    bool operator==(const CaptureSettings&) const = default;
};

// Play's normalizers: a known value, or nullopt for anything else (the caller keeps its default).
std::optional<std::wstring> normalizeResolution(std::wstring_view value);
std::optional<std::wstring> normalizeAspect(std::wstring_view value);
std::optional<std::wstring> normalizeEye(std::wstring_view value);
std::optional<int> normalizeFps(std::wstring_view value);
int clampBitrate(double mbps);

// Output size for a resolution setting: {0, 0} for auto (the toolkit's native size).
struct VideoSize {
    int width = 0, height = 0;
};
VideoSize videoSize(std::wstring_view resolution);

// Arguments after the exe for "record undistorted" (quoted where needed), as Play passes them. `silent` drops
// both audio tracks (test recordings).
std::wstring recordArguments(const CaptureSettings& s, const std::wstring& outputDir, bool silent);

// Whether a PimaxToolkit command line captures the headset's mirror (record, instant replay, a screenshot or a
// frame dump), so quad layers must be drawn into the eye buffer meanwhile. "record stop", "replay save" and the
// mirror window ("stream") don't count.
bool isMirrorCaptureCommand(std::wstring_view commandLine);

// Sets a top-level key of a JSON object document to `rawValue` (already JSON: "\"text\"", "30", "true"), keeping
// everything else byte for byte. A missing key is appended. False if the text isn't a JSON object.
bool setJsonValue(std::string& json, std::string_view key, std::string_view rawValue);
// `text` as a JSON string literal (quotes and escapes), UTF-8.
std::string jsonString(std::wstring_view text);

}  // namespace pd
