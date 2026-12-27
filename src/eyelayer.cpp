#include "eyelayer.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "log.h"
#include "models.h"
#include "shaders.h"

namespace pd {

namespace {
constexpr UINT kMaxVertices = 6 * 128;  // lasers, dots and two controller outlines (~20 strokes each)

Pose fromPvr(const pvrPosef& p) {
    return {{p.Orientation.x, p.Orientation.y, p.Orientation.z, p.Orientation.w},
            {p.Position.x, p.Position.y, p.Position.z}};
}

Vec3 normalized(Vec3 v) {
    const float len = length(v);
    return len > 1e-6f ? v * (1.0f / len) : Vec3{0, 0, 0};
}

void set4(float (&dst)[4], Vec3 v, float w = 0) {
    dst[0] = v.x;
    dst[1] = v.y;
    dst[2] = v.z;
    dst[3] = w;
}

winrt::com_ptr<ID3DBlob> compile(const char* source, size_t size, const char* name, const char* entry,
                                 const char* target) {
    winrt::com_ptr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(source, size, name, nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                  code.put(), errors.put());
    if (FAILED(hr)) {
        LOG("shader %s/%s failed: %s", name, entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
        return nullptr;
    }
    return code;
}
}  // namespace

EnvConstants makeEnvConstants(const Pose& eye, const pvrFovPort& fov, const EnvironmentParams& params, int width,
                              int height) {
    EnvConstants c{};
    set4(c.eyeRight, rotate(eye.orientation, {1, 0, 0}));
    set4(c.eyeUp, rotate(eye.orientation, {0, 1, 0}));
    set4(c.eyeBack, rotate(eye.orientation, {0, 0, 1}));
    set4(c.eyePos, eye.position);
    c.tans[0] = fov.LeftTan;
    c.tans[1] = fov.RightTan;
    c.tans[2] = fov.UpTan;
    c.tans[3] = fov.DownTan;
    c.anchor[0] = params.anchor.position.x;
    c.anchor[1] = params.anchor.position.z;
    c.anchor[2] = yawOf(params.anchor.orientation);
    c.anchor[3] = params.timeS;
    c.viewport[0] = static_cast<float>(width);
    c.viewport[1] = static_cast<float>(height);
    c.viewport[2] = params.brightness;
    if (params.picture && params.pictureWidth > 0 && params.pictureHeight > 0) {
        const float aspect = static_cast<float>(params.pictureWidth) / static_cast<float>(params.pictureHeight);
        if (std::fabs(aspect - 2.0f) < 0.01f) {
            c.picture[0] = 2 * kPi;
        } else {
            // Half of the way around, or a quarter (and so on) for tall ones so they aren't cut off. With an even
            // number of them, each the mirror image of the next, the last one meets the first.
            constexpr float kMaxHalfHeight = 1.19f;  // 50 degrees up and down
            const float pairs = std::max(1.0f, std::round(kPi / (2 * kMaxHalfHeight * aspect)));
            c.picture[0] = kPi / pairs;
            c.picture[1] = c.picture[0] / aspect / 2;
        }
        c.picture[2] = static_cast<float>(params.pictureWidth) / c.picture[0];
        c.picture[3] = std::max(0.0f, std::log2(static_cast<float>(params.pictureHeight)) - 3);  // an eighth of its height
    }
    return c;
}

bool EyeLayer::initialize(pvrEnvHandle env, pvrSessionHandle session, ID3D11Device* device,
                          ID3D11DeviceContext* context, float pixelDensity, const char* name) {
    m_env = env;
    m_session = session;
    m_device = device;
    m_context = context;

    for (int eye = 0; eye < 2; ++eye) {
        const auto eyeType = static_cast<pvrEyeType>(eye);
        if (pvr_getEyeRenderInfo(session, eyeType, &m_renderInfo[eye]) != pvr_success) {
            LOG("%s layer: pvr_getEyeRenderInfo failed", name);
            return false;
        }
        pvrSizei size{};
        pvr_getFovTextureSize(session, eyeType, m_renderInfo[eye].Fov, pixelDensity, &size);

        EyeTarget& t = m_eyes[eye];
        t.width = size.w;
        t.height = size.h;
        pvrTextureSwapChainDesc desc{};
        desc.Type = pvrTexture_2D;
        desc.Format = PVR_FORMAT_R8G8B8A8_UNORM_SRGB;
        desc.ArraySize = 1;
        desc.Width = size.w;
        desc.Height = size.h;
        desc.MipLevels = 1;
        desc.SampleCount = 1;
        desc.StaticImage = pvrFalse;
        desc.MiscFlags = pvrTextureMisc_DX_Typeless;
        desc.BindFlags = pvrTextureBind_DX_RenderTarget;
        const pvrResult r = pvr_createTextureSwapChainDX(session, device, &desc, &t.chain);
        if (r != pvr_success) {
            LOG("%s layer: swapchain creation failed (%d)", name, r);
            return false;
        }
        int length = 0;
        pvr_getTextureSwapChainLength(session, t.chain, &length);
        for (int i = 0; i < length; ++i) {
            winrt::com_ptr<ID3D11Texture2D> tex;
            pvr_getTextureSwapChainBufferDX(session, t.chain, i, IID_PPV_ARGS(tex.put()));
            D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
            rtvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;  // the buffers are typeless
            rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            winrt::com_ptr<ID3D11RenderTargetView> rtv;
            winrt::check_hresult(device->CreateRenderTargetView(tex.get(), &rtvDesc, rtv.put()));
            t.rtvs.push_back(rtv);
        }
        const auto& f = m_renderInfo[eye].Fov;
        LOG("%s layer eye %d: %dx%d, fov tan L%.2f R%.2f U%.2f D%.2f", name, eye, size.w, size.h, f.LeftTan,
            f.RightTan, f.UpTan, f.DownTan);
    }
    return createPipelines();
}

bool EyeLayer::createPipelines() {
    auto primVs = compile(shaders::kPrimitives, sizeof shaders::kPrimitives - 1, "primitives", "vs", "vs_5_0");
    auto primPs = compile(shaders::kPrimitives, sizeof shaders::kPrimitives - 1, "primitives", "ps", "ps_5_0");
    auto envVs = compile(shaders::kEnvironment, sizeof shaders::kEnvironment - 1, "environment", "vs", "vs_5_0");
    auto envPs = compile(shaders::kEnvironment, sizeof shaders::kEnvironment - 1, "environment", "ps", "ps_5_0");
    auto texVs = compile(shaders::kTextured, sizeof shaders::kTextured - 1, "textured", "vs", "vs_5_0");
    auto texPs = compile(shaders::kTextured, sizeof shaders::kTextured - 1, "textured", "ps", "ps_5_0");
    if (!primVs || !primPs || !envVs || !envPs || !texVs || !texPs) return false;

    auto picturePs = compile(shaders::kPicture, sizeof shaders::kPicture - 1, "picture", "ps", "ps_5_0");
    if (picturePs) {
        winrt::check_hresult(m_device->CreatePixelShader(picturePs->GetBufferPointer(), picturePs->GetBufferSize(), nullptr,
                                                         m_picturePs.put()));
        D3D11_SAMPLER_DESC ps{};
        ps.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        ps.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        ps.AddressV = ps.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        ps.MaxLOD = D3D11_FLOAT32_MAX;
        winrt::check_hresult(m_device->CreateSamplerState(&ps, m_panoramaSampler.put()));
        ps.AddressU = D3D11_TEXTURE_ADDRESS_MIRROR;
        winrt::check_hresult(m_device->CreateSamplerState(&ps, m_pictureSampler.put()));
    }

    auto meshVs = compile(shaders::kMesh, sizeof shaders::kMesh - 1, "mesh", "vs", "vs_5_0");
    auto meshPs = compile(shaders::kMesh, sizeof shaders::kMesh - 1, "mesh", "ps", "ps_5_0");
    if (!meshVs || !meshPs) return false;
    winrt::check_hresult(
        m_device->CreateVertexShader(meshVs->GetBufferPointer(), meshVs->GetBufferSize(), nullptr, m_meshVs.put()));
    winrt::check_hresult(
        m_device->CreatePixelShader(meshPs->GetBufferPointer(), meshPs->GetBufferSize(), nullptr, m_meshPs.put()));
    const D3D11_INPUT_ELEMENT_DESC meshElements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(MeshVertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(MeshVertex, normal), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(MeshVertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    winrt::check_hresult(m_device->CreateInputLayout(meshElements, ARRAYSIZE(meshElements), meshVs->GetBufferPointer(),
                                                     meshVs->GetBufferSize(), m_meshInputLayout.put()));
    D3D11_BUFFER_DESC mcb{};
    mcb.ByteWidth = sizeof(float) * 40;  // two 4x4 matrices + two float4
    mcb.Usage = D3D11_USAGE_DYNAMIC;
    mcb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    mcb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    winrt::check_hresult(m_device->CreateBuffer(&mcb, nullptr, m_meshConstants.put()));
    D3D11_DEPTH_STENCIL_DESC dt{};
    dt.DepthEnable = TRUE;
    dt.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dt.DepthFunc = D3D11_COMPARISON_LESS;
    winrt::check_hresult(m_device->CreateDepthStencilState(&dt, m_depthTest.put()));

    winrt::check_hresult(
        m_device->CreateVertexShader(texVs->GetBufferPointer(), texVs->GetBufferSize(), nullptr, m_texVs.put()));
    winrt::check_hresult(
        m_device->CreatePixelShader(texPs->GetBufferPointer(), texPs->GetBufferSize(), nullptr, m_texPs.put()));
    const D3D11_INPUT_ELEMENT_DESC texElements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(TexVertex, clip), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(TexVertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    winrt::check_hresult(m_device->CreateInputLayout(texElements, ARRAYSIZE(texElements), texVs->GetBufferPointer(),
                                                     texVs->GetBufferSize(), m_texInputLayout.put()));
    D3D11_BUFFER_DESC tvb{};
    tvb.ByteWidth = sizeof(TexVertex) * kMaxVertices;
    tvb.Usage = D3D11_USAGE_DYNAMIC;
    tvb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    tvb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    winrt::check_hresult(m_device->CreateBuffer(&tvb, nullptr, m_texVertexBuffer.put()));
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_ANISOTROPIC;  // screens are seen at an angle and minified; keep text crisp
    sd.MaxAnisotropy = 16;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    winrt::check_hresult(m_device->CreateSamplerState(&sd, m_sampler.put()));

    winrt::check_hresult(
        m_device->CreateVertexShader(primVs->GetBufferPointer(), primVs->GetBufferSize(), nullptr, m_primVs.put()));
    winrt::check_hresult(
        m_device->CreatePixelShader(primPs->GetBufferPointer(), primPs->GetBufferSize(), nullptr, m_primPs.put()));
    winrt::check_hresult(
        m_device->CreateVertexShader(envVs->GetBufferPointer(), envVs->GetBufferSize(), nullptr, m_envVs.put()));
    winrt::check_hresult(
        m_device->CreatePixelShader(envPs->GetBufferPointer(), envPs->GetBufferSize(), nullptr, m_envPs.put()));

    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, clip), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, uvk), D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    winrt::check_hresult(m_device->CreateInputLayout(elements, ARRAYSIZE(elements), primVs->GetBufferPointer(),
                                                     primVs->GetBufferSize(), m_inputLayout.put()));

    D3D11_BUFFER_DESC vb{};
    vb.ByteWidth = sizeof(Vertex) * kMaxVertices;
    vb.Usage = D3D11_USAGE_DYNAMIC;
    vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    winrt::check_hresult(m_device->CreateBuffer(&vb, nullptr, m_vertexBuffer.put()));

    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(EnvConstants);
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    winrt::check_hresult(m_device->CreateBuffer(&cb, nullptr, m_envConstants.put()));

    D3D11_BLEND_DESC blend{};
    auto& rt = blend.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    winrt::check_hresult(m_device->CreateBlendState(&blend, m_premultipliedBlend.put()));

    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    winrt::check_hresult(m_device->CreateRasterizerState(&raster, m_raster.put()));

    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = FALSE;
    winrt::check_hresult(m_device->CreateDepthStencilState(&depth, m_noDepth.put()));
    return true;
}

void EyeLayer::shutdown() {
    for (auto& t : m_eyes) {
        t.rtvs.clear();
        if (t.chain) pvr_destroyTextureSwapChain(m_session, t.chain);
        t.chain = nullptr;
    }
}

template <class DrawFn>
bool EyeLayer::renderEyes(const pvrPosef& headPose, double sensorSampleTime, unsigned flags, pvrLayerEyeFov& layer,
                          DrawFn&& draw) {
    const pvrPosef hmdToEye[2] = {m_renderInfo[0].HmdToEyePose, m_renderInfo[1].HmdToEyePose};
    pvrPosef eyePoses[2];
    pvr_calcEyePoses(m_env, headPose, hmdToEye, eyePoses);

    layer = {};
    layer.Header.Type = pvrLayerType_EyeFov;
    layer.Header.Flags = flags;
    layer.SensorSampleTime = sensorSampleTime;

    m_context->OMSetDepthStencilState(m_noDepth.get(), 0);
    m_context->RSSetState(m_raster.get());

    for (int eye = 0; eye < 2; ++eye) {
        EyeTarget& t = m_eyes[eye];
        int index = 0;
        if (pvr_getTextureSwapChainCurrentIndex(m_session, t.chain, &index) != pvr_success || index < 0 ||
            index >= static_cast<int>(t.rtvs.size())) {
            return false;
        }
        ID3D11RenderTargetView* rtv = t.rtvs[index].get();
        const float clear[4] = {0, 0, 0, 0};
        m_context->ClearRenderTargetView(rtv, clear);
        m_context->OMSetRenderTargets(1, &rtv, nullptr);
        const D3D11_VIEWPORT vp{0, 0, static_cast<float>(t.width), static_cast<float>(t.height), 0, 1};
        m_context->RSSetViewports(1, &vp);

        draw(eye, fromPvr(eyePoses[eye]), m_renderInfo[eye].Fov, t.width, t.height);

        m_context->OMSetRenderTargets(0, nullptr, nullptr);
        pvr_commitTextureSwapChain(m_session, t.chain);

        layer.ColorTexture[eye] = t.chain;
        layer.Viewport[eye] = {0, 0, t.width, t.height};
        layer.Fov[eye] = m_renderInfo[eye].Fov;
        layer.RenderPose[eye] = eyePoses[eye];
    }
    return true;
}

void EyeLayer::buildVertices(const Pose& eye, const pvrFovPort& fov, const std::vector<Ribbon>& ribbons,
                             const std::vector<Dot>& dots) {
    m_vertices.clear();
    const Quat toEye = conjugate(eye.orientation);
    auto project = [&](Vec3 world, Color c, float u, float v, float kind) {
        const Clip clip =
            projectToClip(rotate(toEye, world - eye.position), fov.LeftTan, fov.RightTan, fov.UpTan, fov.DownTan);
        return Vertex{{clip.x, clip.y, clip.z, clip.w}, {c.r, c.g, c.b, c.a}, {u, v, kind}};
    };
    auto quad = [&](const Vertex& a0, const Vertex& a1, const Vertex& b0, const Vertex& b1) {
        if (m_vertices.size() + 6 > kMaxVertices) return;
        m_vertices.insert(m_vertices.end(), {a0, a1, b1, a0, b1, b0});
    };

    for (const auto& r : ribbons) {
        // Widen perpendicular to both the ribbon and the view direction so it always faces the eye.
        const Vec3 side = normalized(cross(r.b - r.a, eye.position - r.a)) * (r.widthM * 0.5f);
        quad(project(r.a - side, r.colorA, 0, -1, 0), project(r.a + side, r.colorA, 0, 1, 0),
             project(r.b - side, r.colorB, 1, -1, 0), project(r.b + side, r.colorB, 1, 1, 0));
    }
    const Vec3 right = rotate(eye.orientation, {1, 0, 0});
    const Vec3 up = rotate(eye.orientation, {0, 1, 0});
    for (const auto& d : dots) {
        const Vec3 rx = right * d.radiusM, uy = up * d.radiusM;
        quad(project(d.center - rx - uy, d.color, -1, -1, 1), project(d.center - rx + uy, d.color, -1, 1, 1),
             project(d.center + rx - uy, d.color, 1, -1, 1), project(d.center + rx + uy, d.color, 1, 1, 1));
    }
}

bool EyeLayer::ensureDepth() {
    for (int eye = 0; eye < 2; ++eye) {
        if (m_depth[eye]) continue;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = m_eyes[eye].width;
        td.Height = m_eyes[eye].height;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_D32_FLOAT;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        winrt::com_ptr<ID3D11Texture2D> tex;
        if (FAILED(m_device->CreateTexture2D(&td, nullptr, tex.put())) ||
            FAILED(m_device->CreateDepthStencilView(tex.get(), nullptr, m_depth[eye].put()))) {
            LOG("eye layer: cannot create depth buffer");
            return false;
        }
    }
    return true;
}

void EyeLayer::drawMeshes(const Pose& eye, const pvrFovPort& fov, int eyeIndex, ID3D11RenderTargetView* rtv,
                          const std::vector<MeshDraw>& meshes) {
    m_context->ClearDepthStencilView(m_depth[eyeIndex].get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    m_context->OMSetRenderTargets(1, &rtv, m_depth[eyeIndex].get());
    m_context->OMSetDepthStencilState(m_depthTest.get(), 0);
    m_context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    m_context->IASetInputLayout(m_meshInputLayout.get());
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->VSSetShader(m_meshVs.get(), nullptr, 0);
    m_context->PSSetShader(m_meshPs.get(), nullptr, 0);
    ID3D11Buffer* cb = m_meshConstants.get();
    ID3D11SamplerState* sampler = m_sampler.get();
    m_context->VSSetConstantBuffers(0, 1, &cb);
    m_context->PSSetSamplers(0, 1, &sampler);

    const Pose worldToEye = inverse(eye);
    for (const auto& m : meshes) {
        if (!m.mesh || !m.mesh->valid()) continue;
        struct {
            float modelToEye[16];
            float modelToWorld[16];
            float tans[4];
            float depthRange[4];
        } c{};
        poseToRowMajor(compose(worldToEye, m.pose), c.modelToEye);
        poseToRowMajor(m.pose, c.modelToWorld);
        c.tans[0] = fov.LeftTan, c.tans[1] = fov.RightTan, c.tans[2] = fov.UpTan, c.tans[3] = fov.DownTan;
        c.depthRange[0] = 0.02f, c.depthRange[1] = 50.0f;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) continue;
        std::memcpy(mapped.pData, &c, sizeof c);
        m_context->Unmap(cb, 0);
        ID3D11Buffer* vb = m.mesh->vertices.get();
        const UINT stride = sizeof(MeshVertex), offset = 0;
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        ID3D11ShaderResourceView* srv = m.mesh->albedo.get();
        m_context->PSSetShaderResources(0, 1, &srv);
        m_context->Draw(m.mesh->vertexCount, 0);
    }
    ID3D11ShaderResourceView* none = nullptr;
    m_context->PSSetShaderResources(0, 1, &none);
    m_context->OMSetRenderTargets(1, &rtv, nullptr);
    m_context->OMSetDepthStencilState(m_noDepth.get(), 0);
}

bool EyeLayer::renderPrimitives(const pvrPosef& headPose, double sensorSampleTime, const std::vector<Ribbon>& ribbons,
                                const std::vector<Dot>& dots, const std::vector<MeshDraw>& meshes, pvrLayerEyeFov& layer) {
    if (ribbons.empty() && dots.empty() && meshes.empty()) return false;
    const bool withMeshes = !meshes.empty() && ensureDepth();

    ID3D11Buffer* vb = m_vertexBuffer.get();
    const UINT stride = sizeof(Vertex), offset = 0;
    auto bindPrimitives = [&] {
        m_context->IASetInputLayout(m_inputLayout.get());
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        m_context->VSSetShader(m_primVs.get(), nullptr, 0);
        m_context->PSSetShader(m_primPs.get(), nullptr, 0);
        m_context->OMSetBlendState(m_premultipliedBlend.get(), nullptr, 0xffffffff);
    };

    return renderEyes(headPose, sensorSampleTime, 0, layer, [&](int eyeIndex, const Pose& eye, const pvrFovPort& fov, int, int) {
        if (withMeshes) {
            ID3D11RenderTargetView* rtv = nullptr;
            m_context->OMGetRenderTargets(1, &rtv, nullptr);  // the buffer renderEyes bound for this eye
            drawMeshes(eye, fov, eyeIndex, rtv, meshes);
            if (rtv) rtv->Release();
        }
        bindPrimitives();
        buildVertices(eye, fov, ribbons, dots);
        if (m_vertices.empty()) return;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(m_context->Map(vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, m_vertices.data(), m_vertices.size() * sizeof(Vertex));
            m_context->Unmap(vb, 0);
            m_context->Draw(static_cast<UINT>(m_vertices.size()), 0);
        }
    });
}

bool EyeLayer::renderTexturedQuads(const pvrPosef& headPose, double sensorSampleTime,
                                   const std::vector<TexturedQuad>& quads, pvrLayerEyeFov& layer) {
    if (quads.empty()) return false;

    ID3D11Buffer* vb = m_texVertexBuffer.get();
    ID3D11SamplerState* sampler = m_sampler.get();
    const UINT stride = sizeof(TexVertex), offset = 0;
    m_context->IASetInputLayout(m_texInputLayout.get());
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    m_context->VSSetShader(m_texVs.get(), nullptr, 0);
    m_context->PSSetShader(m_texPs.get(), nullptr, 0);
    m_context->PSSetSamplers(0, 1, &sampler);
    m_context->OMSetBlendState(m_premultipliedBlend.get(), nullptr, 0xffffffff);

    return renderEyes(headPose, sensorSampleTime, 0, layer, [&](int, const Pose& eye, const pvrFovPort& fov, int, int) {
        const Quat toEye = conjugate(eye.orientation);
        auto vertex = [&](const TexturedQuad& q, float x, float y, float u, float v) {
            const Vec3 world = q.pose.position + rotate(q.pose.orientation, {x * q.widthM, y * q.heightM, 0});
            const Clip c =
                projectToClip(rotate(toEye, world - eye.position), fov.LeftTan, fov.RightTan, fov.UpTan, fov.DownTan);
            return TexVertex{{c.x, c.y, c.z, c.w}, {u, v}};
        };
        m_texVertices.clear();
        for (const auto& q : quads) {
            if (m_texVertices.size() + 6 > kMaxVertices) break;
            const TexVertex tl = vertex(q, -0.5f, 0.5f, 0, 0), tr = vertex(q, 0.5f, 0.5f, 1, 0);
            const TexVertex bl = vertex(q, -0.5f, -0.5f, 0, 1), br = vertex(q, 0.5f, -0.5f, 1, 1);
            m_texVertices.insert(m_texVertices.end(), {tl, tr, br, tl, br, bl});
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
        std::memcpy(mapped.pData, m_texVertices.data(), m_texVertices.size() * sizeof(TexVertex));
        m_context->Unmap(vb, 0);
        for (size_t i = 0; i < quads.size() && (i + 1) * 6 <= m_texVertices.size(); ++i) {
            ID3D11ShaderResourceView* srv = quads[i].srv;
            m_context->PSSetShaderResources(0, 1, &srv);
            m_context->Draw(6, static_cast<UINT>(i * 6));
        }
        ID3D11ShaderResourceView* none = nullptr;
        m_context->PSSetShaderResources(0, 1, &none);
    });
}

bool EyeLayer::renderEnvironment(const pvrPosef& headPose, double sensorSampleTime, const EnvironmentParams& params,
                                 pvrLayerEyeFov& layer) {
    ID3D11Buffer* cb = m_envConstants.get();
    m_context->IASetInputLayout(nullptr);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->VSSetShader(m_envVs.get(), nullptr, 0);
    const bool picture = params.picture && m_picturePs;
    m_context->PSSetShader(picture ? m_picturePs.get() : m_envPs.get(), nullptr, 0);
    if (picture) {
        const bool panorama = makeEnvConstants({}, {}, params, 1, 1).picture[1] == 0;
        ID3D11SamplerState* sampler = panorama ? m_panoramaSampler.get() : m_pictureSampler.get();
        m_context->PSSetShaderResources(0, 1, &params.picture);
        m_context->PSSetSamplers(0, 1, &sampler);
    }
    m_context->PSSetConstantBuffers(0, 1, &cb);
    m_context->OMSetBlendState(nullptr, nullptr, 0xffffffff);

    const bool ok = renderEyes(headPose, sensorSampleTime, pvrLayerFlag_Opaque, layer,
                      [&](int, const Pose& eye, const pvrFovPort& fov, int width, int height) {
                          const EnvConstants c = makeEnvConstants(eye, fov, params, width, height);
                          D3D11_MAPPED_SUBRESOURCE mapped{};
                          if (SUCCEEDED(m_context->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                              std::memcpy(mapped.pData, &c, sizeof c);
                              m_context->Unmap(cb, 0);
                              m_context->Draw(3, 0);
                          }
                      });
    if (picture) {
        ID3D11ShaderResourceView* none = nullptr;
        m_context->PSSetShaderResources(0, 1, &none);
    }
    return ok;
}

}  // namespace pd
