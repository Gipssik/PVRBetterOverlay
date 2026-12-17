#pragma once

// The real controller models (the same OBJ + texture SteamVR renders). Crystal controllers come from Pimax's
// SteamVR driver: <Pimax>\SteamVRSupport\drivers\aapvr\resources\rendermodels\crystal_controller_{left,right};
// Index controllers and Vive wands from SteamVR itself, which Lighthouse tracking needs anyway.

#include <d3d11.h>

#include <string>

#include <winrt/base.h>

#include "controllers.h"
#include "vrmath.h"

namespace pd {

struct Mesh {
    winrt::com_ptr<ID3D11Buffer> vertices;  // MeshVertex triangle list
    UINT vertexCount = 0;
    winrt::com_ptr<ID3D11ShaderResourceView> albedo;  // sRGB texture with mips
    bool valid() const { return vertices && vertexCount > 0 && albedo; }
};

struct MeshVertex {
    float position[3];
    float normal[3];
    float uv[2];
};

struct ControllerModel {
    Mesh mesh;
    // Transform from the runtime's hand pose to the model's frame (see models.cpp for how it's derived).
    Pose handToModel;
    // Where the controller's aim ray starts, relative to the hand pose (for drawing the laser from the tip).
    Pose handToAim;
};

// hand: 0 = left, 1 = right. An unknown kind gets the Crystal model. Returns a model with an invalid mesh if the files can't be loaded.
ControllerModel loadControllerModel(ID3D11Device* device, ID3D11DeviceContext* context, ControllerKind kind, int hand);

}  // namespace pd
