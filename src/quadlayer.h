#pragma once

// One image the overlay shows as a quad layer this frame (a widget, a window, a window's bar), with what's
// needed to draw it into an eye buffer instead when the runtime's layers run out or while recording.

#include <d3d11.h>

#include "PVR_API.h"
#include "vrmath.h"

namespace pd {

struct QuadLayer {
    pvrTextureSwapChain chain = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    int width = 0, height = 0;  // texture pixels
    Pose pose;                  // relative to the head when headLocked, else world
    Pose worldPose;             // world, always (for drawing it into an eye buffer instead)
    float widthM = 0, heightM = 0;
    bool headLocked = false;
};

}  // namespace pd
