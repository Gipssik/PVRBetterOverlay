#pragma once

// The real Crystal controller models, loaded from Pimax's SteamVR driver (the same OBJ + texture SteamVR
// renders): <Pimax>\SteamVRSupport\drivers\aapvr\resources\rendermodels\crystal_controller_{left,right}.

#include <d3d11.h>

#include <string>

#include <winrt/base.h>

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

// hand: 0 = left, 1 = right. Returns a model with an invalid mesh if the files can't be loaded.
ControllerModel loadControllerModel(ID3D11Device* device, ID3D11DeviceContext* context, int hand);

}  // namespace pd
