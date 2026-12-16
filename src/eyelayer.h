#pragma once

// A stereo (EyeFov) layer we render ourselves. Two uses:
//  - transparent, on top of the screen quads: lasers and cursor dots (renderPrimitives)
//  - opaque, behind the screen quads: the procedural environment (renderEnvironment)
//
// Primitives are tiny, so their vertices are projected to clip space on the CPU each frame and the GPU
// only rasterizes them. The environment is a full-screen pixel shader that ray-traces sky and floor.

#include <d3d11.h>

#include <vector>

#include <winrt/base.h>

#include "PVR_API.h"
#include "PVR_API_D3D.h"
#include "vrmath.h"

namespace pd {

struct Color {
    float r = 1, g = 1, b = 1, a = 1;
};

// A camera-facing strip from a to b (e.g. a laser). Color fades linearly from colorA to colorB.
struct Ribbon {
    Vec3 a, b;
    float widthM = 0.004f;
    Color colorA, colorB;
};

// A camera-facing disc.
struct Dot {
    Vec3 center;
    float radiusM = 0.006f;
    Color color;
};

struct Mesh;
// A mesh placed in the world (controller models).
struct MeshDraw {
    const Mesh* mesh = nullptr;
    Pose pose;
};

// A flat textured rectangle in the world (a screen or a UI panel), facing +Z in its local space.
struct TexturedQuad {
    Pose pose;
    float widthM = 0, heightM = 0;
    ID3D11ShaderResourceView* srv = nullptr;
};

struct EnvironmentParams {
    Pose anchor;        // where the screens are centered; the scenery is laid out around their heading
    float timeS = 0;    // drives the slow cloud drift
    float brightness = 1.0f;  // theater mode dims the scenery
    ID3D11ShaderResourceView* picture = nullptr;  // the user's own picture instead of the scenery
    int pictureWidth = 0, pictureHeight = 0;
};

// Constant buffer of the environment shader (shaders::kEnvironment).
struct EnvConstants {
    float eyeRight[4];
    float eyeUp[4];
    float eyeBack[4];
    float eyePos[4];
    float tans[4];
    float anchor[4];
    float viewport[4];
    float picture[4];  // kPicture only
};
static_assert(sizeof(EnvConstants) % 16 == 0);

EnvConstants makeEnvConstants(const Pose& eye, const pvrFovPort& fov, const EnvironmentParams& params, int width,
                              int height);

class EyeLayer {
public:
    bool initialize(pvrEnvHandle env, pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context,
                    float pixelDensity, const char* name);
    void shutdown();

    // Returns false when there is nothing to draw (submit nothing).
    // Meshes are drawn first (opaque, depth tested), then ribbons and dots on top.
    bool renderPrimitives(const pvrPosef& headPose, double sensorSampleTime, const std::vector<Ribbon>& ribbons,
                          const std::vector<Dot>& dots, const std::vector<MeshDraw>& meshes, pvrLayerEyeFov& layer);
    bool renderEnvironment(const pvrPosef& headPose, double sensorSampleTime, const EnvironmentParams& params,
                           pvrLayerEyeFov& layer);
    // Transparent layer with the given quads, drawn in order (later ones on top).
    bool renderTexturedQuads(const pvrPosef& headPose, double sensorSampleTime, const std::vector<TexturedQuad>& quads,
                             pvrLayerEyeFov& layer);

private:
    struct Vertex {
        float clip[4];
        float color[4];
        float uvk[3];  // uv across the primitive, k = 0 ribbon / 1 dot
    };
    struct EyeTarget {
        pvrTextureSwapChain chain = nullptr;
        std::vector<winrt::com_ptr<ID3D11RenderTargetView>> rtvs;
        int width = 0, height = 0;
    };

    bool createPipelines();
    void buildVertices(const Pose& eye, const pvrFovPort& fov, const std::vector<Ribbon>& ribbons,
                       const std::vector<Dot>& dots);

    // Runs draw(eyeIndex, eyePose, fov, viewportW, viewportH) with each eye's buffer bound and cleared,
    // then commits and fills `layer`.
    template <class DrawFn>
    bool renderEyes(const pvrPosef& headPose, double sensorSampleTime, unsigned flags, pvrLayerEyeFov& layer,
                    DrawFn&& draw);

    pvrEnvHandle m_env = nullptr;
    pvrSessionHandle m_session = nullptr;
    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    EyeTarget m_eyes[2];
    pvrEyeRenderInfo m_renderInfo[2] = {};

    // Primitive pipeline
    winrt::com_ptr<ID3D11VertexShader> m_primVs;
    winrt::com_ptr<ID3D11PixelShader> m_primPs;
    winrt::com_ptr<ID3D11InputLayout> m_inputLayout;
    winrt::com_ptr<ID3D11Buffer> m_vertexBuffer;
    winrt::com_ptr<ID3D11BlendState> m_premultipliedBlend;
    std::vector<Vertex> m_vertices;

    // Textured quad pipeline
    struct TexVertex {
        float clip[4];
        float uv[2];
    };
    winrt::com_ptr<ID3D11VertexShader> m_texVs;
    winrt::com_ptr<ID3D11PixelShader> m_texPs;
    winrt::com_ptr<ID3D11InputLayout> m_texInputLayout;
    winrt::com_ptr<ID3D11Buffer> m_texVertexBuffer;
    winrt::com_ptr<ID3D11SamplerState> m_sampler;
    std::vector<TexVertex> m_texVertices;

    // Mesh pipeline (controller models), with a depth buffer per eye created on first use.
    bool ensureDepth();
    void drawMeshes(const Pose& eye, const pvrFovPort& fov, int eyeIndex, ID3D11RenderTargetView* rtv,
                    const std::vector<MeshDraw>& meshes);
    winrt::com_ptr<ID3D11VertexShader> m_meshVs;
    winrt::com_ptr<ID3D11PixelShader> m_meshPs;
    winrt::com_ptr<ID3D11InputLayout> m_meshInputLayout;
    winrt::com_ptr<ID3D11Buffer> m_meshConstants;
    winrt::com_ptr<ID3D11DepthStencilState> m_depthTest;
    winrt::com_ptr<ID3D11DepthStencilView> m_depth[2];

    // Environment pipeline
    winrt::com_ptr<ID3D11VertexShader> m_envVs;
    winrt::com_ptr<ID3D11PixelShader> m_envPs;
    winrt::com_ptr<ID3D11PixelShader> m_picturePs;  // null if it doesn't compile: the scenery shows instead
    winrt::com_ptr<ID3D11SamplerState> m_panoramaSampler, m_pictureSampler;
    winrt::com_ptr<ID3D11Buffer> m_envConstants;

    winrt::com_ptr<ID3D11RasterizerState> m_raster;
    winrt::com_ptr<ID3D11DepthStencilState> m_noDepth;
};

}  // namespace pd
