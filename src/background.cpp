#include "background.h"

#include <windows.h>

#include <shobjidl.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

#include "log.h"

namespace pd {

namespace {
constexpr double kMaxSide = 8192;               // texture size
constexpr double kMaxPixels = 8192.0 * 4096.0;  // 128 MB

struct Picture {
    std::vector<BYTE> pixels;  // RGBA
    UINT width = 0, height = 0;
};

struct ComScope {
    explicit ComScope(DWORD model) : ok(SUCCEEDED(CoInitializeEx(nullptr, model))) {}
    ~ComScope() {
        if (ok) CoUninitialize();
    }
    bool ok;
};

// How a photo has to be turned to stand upright (EXIF orientation).
WICBitmapTransformOptions uprightTransform(IWICBitmapFrameDecode* frame) {
    winrt::com_ptr<IWICMetadataQueryReader> meta;
    if (FAILED(frame->GetMetadataQueryReader(meta.put()))) return WICBitmapTransformRotate0;
    int orientation = 1;
    for (const wchar_t* query : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(meta->GetMetadataByName(query, &v)) && v.vt == VT_UI2) orientation = v.uiVal;
        PropVariantClear(&v);
    }
    switch (orientation) {
        case 2: return WICBitmapTransformFlipHorizontal;
        case 3: return WICBitmapTransformRotate180;
        case 4: return WICBitmapTransformFlipVertical;
        case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
        case 6: return WICBitmapTransformRotate90;
        case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
        case 8: return WICBitmapTransformRotate270;
        default: return WICBitmapTransformRotate0;
    }
}

// Any format Windows has a codec for. Needs COM on the calling thread.
bool decode(const std::wstring& path, Picture& out) {
    winrt::com_ptr<IWICImagingFactory> wic;
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put()))) ||
        FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) {
        return false;
    }
    const double scale = std::min({1.0, kMaxSide / std::max(w, h), std::sqrt(kMaxPixels / (static_cast<double>(w) * h))});
    const UINT sw = std::max(1u, static_cast<UINT>(w * scale)), sh = std::max(1u, static_cast<UINT>(h * scale));

    winrt::com_ptr<IWICBitmapScaler> scaler;
    winrt::com_ptr<IWICFormatConverter> converter;
    winrt::com_ptr<IWICBitmap> bitmap;
    winrt::com_ptr<IWICBitmapFlipRotator> rotator;
    if (FAILED(wic->CreateBitmapScaler(scaler.put())) ||
        FAILED(scaler->Initialize(frame.get(), sw, sh, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom)) ||
        // In memory before turning it: the rotator reads its source in columns.
        FAILED(wic->CreateBitmapFromSource(converter.get(), WICBitmapCacheOnLoad, bitmap.put())) ||
        FAILED(wic->CreateBitmapFlipRotator(rotator.put())) ||
        FAILED(rotator->Initialize(bitmap.get(), uprightTransform(frame.get()))) ||
        FAILED(rotator->GetSize(&out.width, &out.height))) {
        return false;
    }
    out.pixels.resize(static_cast<size_t>(out.width) * out.height * 4);
    return SUCCEEDED(rotator->CopyPixels(nullptr, out.width * 4, static_cast<UINT>(out.pixels.size()), out.pixels.data()));
}

// Windows' open dialog. Empty if it was cancelled.
std::wstring askForPicture() {
    winrt::com_ptr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put())))) return {};
    const COMDLG_FILTERSPEC filters[] = {
        {L"Pictures", L"*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.heic;*.avif;*.jxr"},
        {L"All files", L"*.*"},
    };
    dialog->SetFileTypes(2, filters);
    dialog->SetTitle(L"Choose a background picture for PVRBetterOverlay");
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR);

    // The overlay has no window of its own; a topmost owner keeps the dialog above the others on the main monitor.
    const HWND owner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
                                       GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2, 0, 0, nullptr, nullptr,
                                       GetModuleHandleW(nullptr), nullptr);
    if (owner) {
        ShowWindow(owner, SW_SHOW);
        SetForegroundWindow(owner);
    }
    std::wstring path;
    winrt::com_ptr<IShellItem> item;
    if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(item.put()))) {
        PWSTR name = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) path = name;
        CoTaskMemFree(name);
    }
    if (owner) DestroyWindow(owner);
    return path;
}

// Copies the picture into the overlay's folder as background<ext>. Returns the file name, or empty.
std::wstring import(const std::wstring& source) {
    const size_t dot = source.find_last_of(L'.');
    const size_t slash = source.find_last_of(L"\\/");
    std::wstring ext = dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash) ? source.substr(dot) : L"";
    const std::wstring name = L"background" + ext, target = appDataDir() + L"\\" + name;
    if (_wcsicmp(source.c_str(), target.c_str()) == 0) return name;
    // Through a temporary file, so a failed copy doesn't cost the picture there is.
    const std::wstring temp = appDataDir() + L"\\background.importing";
    if (!CopyFileW(source.c_str(), temp.c_str(), FALSE)) return {};
    SetFileAttributesW(temp.c_str(), FILE_ATTRIBUTE_NORMAL);
    return MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING) ? name : std::wstring();
}
}  // namespace

struct Background::Shared {
    std::mutex mutex;
    bool choosing = false;
    std::wstring chosen;   // copied, for the caller to load
    std::wstring message;
    bool newMessage = false;
    unsigned generation = 0;  // of `picture`; an older one was replaced or unloaded meanwhile
    std::unique_ptr<Picture> picture;
};

Background::Background() : m_shared(std::make_shared<Shared>()) {}
Background::~Background() = default;

bool Background::choosing() const {
    std::lock_guard lock(m_shared->mutex);
    return m_shared->choosing;
}

void Background::choose() {
    {
        std::lock_guard lock(m_shared->mutex);
        if (m_shared->choosing) return;
        m_shared->choosing = true;
    }
    m_message.clear();
    std::thread([shared = m_shared] {
        std::wstring chosen, message;
        {
            const ComScope com(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            if (const std::wstring source = askForPicture(); !source.empty()) {
                Picture test;
                bool readable = false;
                try {
                    readable = decode(source, test);
                } catch (const std::bad_alloc&) {
                }
                if (!readable) {
                    message = L"Windows can't read that picture.";
                } else if (chosen = import(source); chosen.empty()) {
                    message = L"The picture couldn't be copied.";
                }
                LOG("background: chose %ls -> %ls", source.c_str(), chosen.empty() ? message.c_str() : chosen.c_str());
            }
        }
        std::lock_guard lock(shared->mutex);
        shared->choosing = false;
        shared->chosen = chosen;
        shared->message = message;
        shared->newMessage = true;
    }).detach();
}

void Background::load(const std::wstring& fileName) {
    const unsigned generation = ++m_generation;
    std::thread([shared = m_shared, generation, path = appDataDir() + L"\\" + fileName] {
        auto picture = std::make_unique<Picture>();
        bool ok = false;
        {
            const ComScope com(COINIT_MULTITHREADED);
            try {
                ok = decode(path, *picture);
            } catch (const std::bad_alloc&) {
            }
        }
        if (!ok) LOG("background: cannot read %ls", path.c_str());
        std::lock_guard lock(shared->mutex);
        if (!ok) {
            shared->message = L"The picture couldn't be read. Choose another one.";
            shared->newMessage = true;
        } else if (generation > shared->generation) {
            shared->generation = generation;
            shared->picture = std::move(picture);
        }
    }).detach();
}

void Background::unload() {
    ++m_generation;  // whatever is still loading is not wanted anymore
    m_srv = nullptr;
    m_width = m_height = 0;
}

bool Background::poll(ID3D11Device* device, ID3D11DeviceContext* context, std::wstring& fileName) {
    std::unique_ptr<Picture> picture;
    bool chosen = false;
    {
        std::lock_guard lock(m_shared->mutex);
        if (m_shared->newMessage) m_message = m_shared->message;
        m_shared->newMessage = false;
        if (!m_shared->chosen.empty()) {
            fileName = std::move(m_shared->chosen);
            m_shared->chosen.clear();
            chosen = true;
        }
        if (m_shared->picture) {
            if (m_shared->generation == m_generation) picture = std::move(m_shared->picture);
            m_shared->picture.reset();
        }
    }
    if (picture) {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = picture->width;
        td.Height = picture->height;
        td.MipLevels = 0;  // full chain
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        winrt::com_ptr<ID3D11Texture2D> tex;
        winrt::com_ptr<ID3D11ShaderResourceView> srv;
        if (SUCCEEDED(device->CreateTexture2D(&td, nullptr, tex.put())) &&
            SUCCEEDED(device->CreateShaderResourceView(tex.get(), nullptr, srv.put()))) {
            context->UpdateSubresource(tex.get(), 0, nullptr, picture->pixels.data(), picture->width * 4, 0);
            context->GenerateMips(srv.get());
            m_srv = srv;
            m_width = static_cast<int>(picture->width);
            m_height = static_cast<int>(picture->height);
            LOG("background: %dx%d picture loaded", m_width, m_height);
        } else {
            LOG("background: no texture for a %ux%u picture", picture->width, picture->height);
            m_message = L"Not enough graphics memory for that picture.";
        }
    }
    return chosen;
}

}  // namespace pd
