#pragma once

#include <string>

#include "audio.h"
#include "layout.h"

namespace pd {

// Persisted in %LOCALAPPDATA%\PVRBetterOverlay\settings.ini. Missing keys fall back to these defaults.
struct Settings {
    LayoutParams layout;
    float theaterWidthM = 3.2f;     // theater mode: primary screen only, bigger and farther away
    float theaterDistanceM = 2.4f;
    // Audio defaults from before PVRBetterOverlay first changed them, for "Restore previous" (empty = nothing to restore).
    AudioDefaults audioRestore;
    bool srgb = true;              // declare desktop pixels as sRGB to the compositor
    bool environment = true;       // draw our environment behind the screens when no game is running
    int recordFps = 60;            // recording (PimaxToolkit): frame rate
    int recordBitrateMbps = 30;    // recording: video bitrate
    bool recordSystemAudio = true; // recording: Windows default output device
    bool recordMic = true;         // recording: Windows default microphone
    float pointerPitchDeg = 0.0f;  // tilt the laser relative to the controller's forward axis
    float pointerSmoothing = 0.5f; // 0 = raw, closer to 1 = steadier but laggier cursor
    bool updateCheck = true;       // check GitHub for new releases in the background
    bool fpsCounter = false;       // frame rate in a corner of the view, also over games
    int fpsCorner = 0;             // FpsCorner: 0 top left, 1 top right, 2 bottom left, 3 bottom right
    int fpsSize = 1;               // 0 small, 1 medium, 2 large
    std::wstring updateSkipped;    // release version the user chose to skip ("Skip this version")

    static Settings load(const std::wstring& path);
    void save(const std::wstring& path) const;
};

}  // namespace pd
