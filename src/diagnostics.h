#pragma once

#include <string>

namespace pd {

// Captures one frame of every monitor to <outDir>\monitor_N.bmp and logs the VR layout.
// Needs no headset, so the capture + layout path can be checked on the desktop.
int runCaptureTest(const std::wstring& outDir);

// Renders the environment shader from a few viewpoints to <outDir>\env_*.bmp (no headset needed).
int runEnvironmentPreview(const std::wstring& outDir);

// Renders both controller models with the headset's mesh shader to <outDir>\controller_*.bmp.
int runControllerPreview(const std::wstring& outDir);

// Renders the control panel in a couple of states to <outDir>\panel_*.bmp.
int runPanelPreview(const std::wstring& outDir);

// Writes the VR games Pimax's service knows about to `outFile`. Launches nothing.
int runGamesList(const std::wstring& outFile);
// Live round trip on Pimax EVO profiles with a throwaway profile; leaves the active profile as it was.
int runQualityTest(const std::wstring& outFile);

// Saves a few frames of a video (1, 2, 8, 20, 40 s, where present) as BMPs, to inspect recordings.
int runExtractFrames(const std::wstring& video, const std::wstring& outDir);

// Connects to the Pimax runtime as a regular client, logs what it reports, and exits.
int runProbe();
// Read-only dump of Pimax service settings and profiles.
int runServiceProbe(const std::wstring& outFile);

}  // namespace pd
