#include "models.h"

#include <windows.h>
#include <wincodec.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "log.h"

namespace pd {

using winrt::Windows::Data::Json::JsonObject;

namespace {
std::wstring crystalModelDir(int hand) {
    wchar_t install[MAX_PATH] = L"C:\\Program Files\\Pimax";
    DWORD size = sizeof install;
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Pimax", L"InstallPath", RRF_RT_REG_SZ, nullptr, install, &size);
    return std::wstring(install) + L"\\SteamVRSupport\\drivers\\aapvr\\resources\\rendermodels\\crystal_controller_" +
           (hand == 0 ? L"left" : L"right");
}

// SteamVR's folder, from the file every OpenVR app finds it with. Empty if SteamVR isn't installed.
std::wstring steamVrDir() {
    wchar_t local[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    std::ifstream in(std::wstring(local) + L"\\openvr\\openvrpaths.vrpath");
    if (!in) return {};
    std::stringstream ss;
    ss << in.rdbuf();
    try {
        const auto runtimes = JsonObject::Parse(winrt::to_hstring(ss.str())).GetNamedArray(L"runtime");
        return runtimes.Size() > 0 ? std::wstring(runtimes.GetStringAt(0)) : std::wstring();
    } catch (const winrt::hresult_error&) {
        return {};
    }
}

// Minimal OBJ reader: v / vt / vn / f (polygons fanned into triangles). UVs flipped for D3D.
std::vector<MeshVertex> readObj(const std::wstring& path, std::string* textureName) {
    std::ifstream in(path);
    std::vector<MeshVertex> out;
    if (!in) return out;
    std::vector<Vec3> positions, normals;
    std::vector<std::pair<float, float>> uvs;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string tag;
        s >> tag;
        if (tag == "v") {
            Vec3 p;
            s >> p.x >> p.y >> p.z;
            positions.push_back(p);
        } else if (tag == "vn") {
            Vec3 n;
            s >> n.x >> n.y >> n.z;
            normals.push_back(n);
        } else if (tag == "vt") {
            float u = 0, v = 0;
            s >> u >> v;
            uvs.emplace_back(u, 1.0f - v);
        } else if (tag == "f") {
            std::vector<MeshVertex> poly;
            std::string corner;
            while (s >> corner) {
                int vi = 0, ti = 0, ni = 0;
                if (sscanf_s(corner.c_str(), "%d/%d/%d", &vi, &ti, &ni) < 1) continue;
                MeshVertex mv{};
                if (vi > 0 && vi <= static_cast<int>(positions.size())) {
                    const Vec3& p = positions[vi - 1];
                    mv.position[0] = p.x, mv.position[1] = p.y, mv.position[2] = p.z;
                }
                if (ti > 0 && ti <= static_cast<int>(uvs.size())) mv.uv[0] = uvs[ti - 1].first, mv.uv[1] = uvs[ti - 1].second;
                if (ni > 0 && ni <= static_cast<int>(normals.size())) {
                    const Vec3& n = normals[ni - 1];
                    mv.normal[0] = n.x, mv.normal[1] = n.y, mv.normal[2] = n.z;
                }
                poly.push_back(mv);
            }
            for (size_t i = 1; i + 1 < poly.size(); ++i) out.insert(out.end(), {poly[0], poly[i], poly[i + 1]});
        } else if (tag == "mtllib" && textureName) {
            // The texture is named in the .mtl next to the .obj (map_Kd).
            std::string mtl;
            s >> mtl;
            std::ifstream m(path.substr(0, path.find_last_of(L'\\') + 1) + std::wstring(mtl.begin(), mtl.end()));
            std::string ml;
            while (std::getline(m, ml)) {
                std::istringstream ms(ml);
                std::string mt;
                ms >> mt;
                if (mt == "map_Kd") ms >> *textureName;
            }
        }
    }
    return out;
}

winrt::com_ptr<ID3D11ShaderResourceView> loadTexture(ID3D11Device* device, ID3D11DeviceContext* context,
                                                     const std::wstring& path) {
    winrt::com_ptr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())))) return nullptr;
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    winrt::com_ptr<IWICFormatConverter> converter;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }
    UINT w = 0, h = 0;
    converter->GetSize(&w, &h);
    std::vector<BYTE> pixels(static_cast<size_t>(w) * h * 4);
    if (FAILED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) return nullptr;

    D3D11_TEXTURE2D_DESC td{};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 0;  // full chain: the model is small on screen
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;  // albedo is authored in sRGB
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    winrt::com_ptr<ID3D11Texture2D> tex;
    winrt::com_ptr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateTexture2D(&td, nullptr, tex.put())) ||
        FAILED(device->CreateShaderResourceView(tex.get(), nullptr, srv.put()))) {
        return nullptr;
    }
    context->UpdateSubresource(tex.get(), 0, nullptr, pixels.data(), w * 4, 0);
    context->GenerateMips(srv.get());
    return srv;
}

Pose componentPose(const JsonObject& components, const wchar_t* name) {
    // OpenVR render-model component: origin in meters, rotate_xyz in degrees (only X is used by these models;
    // applied X, then Y, then Z).
    Pose p;
    if (!components.HasKey(name)) return p;
    const auto local = components.GetNamedObject(name).GetNamedObject(L"component_local");
    const auto o = local.GetNamedArray(L"origin");
    const auto r = local.GetNamedArray(L"rotate_xyz");
    p.position = {static_cast<float>(o.GetNumberAt(0)), static_cast<float>(o.GetNumberAt(1)), static_cast<float>(o.GetNumberAt(2))};
    p.orientation = quatFromAxisAngle({0, 0, 1}, degToRad(static_cast<float>(r.GetNumberAt(2)))) *
                    quatFromAxisAngle({0, 1, 0}, degToRad(static_cast<float>(r.GetNumberAt(1)))) *
                    quatFromAxisAngle({1, 0, 0}, degToRad(static_cast<float>(r.GetNumberAt(0))));
    return p;
}
}  // namespace

ControllerModel loadControllerModel(ID3D11Device* device, ID3D11DeviceContext* context, ControllerKind kind,
                                    int hand) {
    ControllerModel model;
    std::wstring dir = crystalModelDir(hand);
    std::wstring base = std::wstring(L"crystal_controller_") + (hand == 0 ? L"left" : L"right");
    const bool steamVrModel = kind == ControllerKind::Index || kind == ControllerKind::Vive;
    if (steamVrModel) {
        const std::wstring steamVr = steamVrDir();
        if (steamVr.empty()) {
            LOG("controller model %d: SteamVR not found, drawing the laser only", hand);
            return model;
        }
        if (kind == ControllerKind::Index) {
            base = std::wstring(L"valve_controller_knu_1_0_") + (hand == 0 ? L"left" : L"right");
            dir = steamVr + L"\\drivers\\indexcontroller\\resources\\rendermodels\\" + base;
        } else {
            base = L"vr_controller_vive_1_5";
            dir = steamVr + L"\\resources\\rendermodels\\" + base;
        }
    }

    std::string textureName;
    const auto vertices = readObj(dir + L"\\" + base + L".obj", &textureName);
    if (vertices.empty() || textureName.empty()) {
        LOG("controller model %d: cannot read %ls", hand, (dir + L"\\" + base + L".obj").c_str());
        return model;
    }
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(vertices.size() * sizeof(MeshVertex));
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    const D3D11_SUBRESOURCE_DATA init{vertices.data(), 0, 0};
    if (FAILED(device->CreateBuffer(&bd, &init, model.mesh.vertices.put()))) return model;
    model.mesh.vertexCount = static_cast<UINT>(vertices.size());
    model.mesh.albedo = loadTexture(device, context, dir + L"\\" + std::wstring(textureName.begin(), textureName.end()));

    if (steamVrModel) {
        // SteamVR draws these right at the device's pose, which is what the runtime passes on as the hand pose.
        model.handToAim = controllerRayOffset(kind, hand);
        LOG("controller model %d: %s, %u vertices, texture %s", hand, controllerKindName(kind), model.mesh.vertexCount,
            model.mesh.albedo ? "ok" : "MISSING");
        return model;
    }

    // Placement. PimaxXR (the open-source Pimax OpenXR runtime) defines the Crystal controller's OpenXR aim
    // pose relative to the runtime's hand pose as: 5 degrees down, 3 cm up, 6 cm forward. The render model
    // declares where that same OpenXR aim pose sits in model space ("openxr_aim"). Lining the two up places
    // the model in the hand exactly as OpenXR games see it:  model = hand * aim * inverse(modelAim).
    model.handToAim = {quatFromAxisAngle({1, 0, 0}, degToRad(-5.0f)), {0, 0.03f, -0.06f}};
    Pose modelAim;
    try {
        std::ifstream jf(dir + L"\\" + base + L".json");
        std::stringstream ss;
        ss << jf.rdbuf();
        const auto json = JsonObject::Parse(winrt::to_hstring(ss.str()));
        modelAim = componentPose(json.GetNamedObject(L"components"), L"openxr_aim");
    } catch (const winrt::hresult_error&) {
        LOG("controller model %d: no component data, using model origin", hand);
    }
    model.handToModel = compose(model.handToAim, inverse(modelAim));
    LOG("controller model %d: %u vertices, texture %s, aim at (%.3f, %.3f, %.3f)", hand, model.mesh.vertexCount,
        model.mesh.albedo ? "ok" : "MISSING", modelAim.position.x, modelAim.position.y, modelAim.position.z);
    return model;
}

}  // namespace pd
