#pragma once

#include <string>

namespace pd {

// Captures one frame of every monitor to <outDir>\monitor_N.bmp and logs the VR layout.
// Needs no headset, so the capture + layout path can be checked on the desktop.
int runCaptureTest(const std::wstring& outDir);

// Lists the windows that can be shown in VR and saves a frame of the first few (or of those whose title
// contains `only`), drawn like in VR (rounded corners), to <outDir>\window_N.bmp. Needs no headset.
int runWindowsTest(const std::wstring& outDir, const std::wstring& only = L"");

// Renders the environment shader from a few viewpoints to <outDir>\env_*.bmp (no headset needed).
int runEnvironmentPreview(const std::wstring& outDir);

// Renders both controller models with the headset's mesh shader to <outDir>\controller_*.bmp.
int runControllerPreview(const std::wstring& outDir);

// Renders the control panel in a couple of states to <outDir>\panel_*.bmp.
int runPanelPreview(const std::wstring& outDir);

// Renders every built-in widget with demo data, once per style, to <outDir>\widgets_<style>.bmp.
int runWidgetPreview(const std::wstring& outDir);

// Starts a plugin like the overlay would and saves a frame of each of its widgets to <outDir>\\plugin_<id>.bmp.
int runPluginTest(const std::wstring& pluginFolder, const std::wstring& outDir);

// Installs a plugin (.zip or folder) into %LOCALAPPDATA%\\PVRBetterOverlay\\plugins, switched off.
int runInstallPlugin(const std::wstring& source);

// Writes the VR games Pimax's service knows about to `outFile`. Launches nothing.
int runGamesList(const std::wstring& outFile);
// Live round trip on Pimax EVO profiles with a throwaway profile; leaves the active profile as it was.
int runQualityTest(const std::wstring& outFile);
// --capture-settings [seconds]: logs Pimax Play's capture settings as the overlay reads them, the recording
// command line they make, and for a while whether Pimax Play is capturing (record mode would be on). Reads only.
int runCaptureSettings(const std::wstring& seconds);

// Saves a few frames of a video (1, 2, 8, 20, 40 s, where present) as BMPs, to inspect recordings.
int runExtractFrames(const std::wstring& video, const std::wstring& outDir);

// Connects to the Pimax runtime as a regular client, logs what it reports, and exits.
int runProbe();
// --test-system: samples the hardware (System widgets) and reads the controller batteries from Pimax Play's
// log for a few seconds, logging what it finds. Needs no headset and doesn't touch the runtime.
int runSystemTest();
// Read-only dump of Pimax service settings and profiles.
int runServiceProbe(const std::wstring& outFile);
// Logs every shortcut press (keys, wheel / joystick and Xbox controller buttons) for a while, as the Shortcuts tab
// would see them.
int runInputWatch(const std::wstring& seconds);

}  // namespace pd
