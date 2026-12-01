#include "texutil.h"

#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include <winrt/base.h>

namespace pd {

bool saveTextureBmp(ID3D11Device* device, ID3D11DeviceContext* ctx, ID3D11Texture2D* src, SIZE size,
                    const std::wstring& path, bool rgba) {
    D3D11_TEXTURE2D_DESC desc{};
    src->GetDesc(&desc);
    desc.Width = size.cx;
    desc.Height = size.cy;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.SampleDesc = {1, 0};
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    winrt::com_ptr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.put()))) return false;
    const D3D11_BOX box{0, 0, 0, static_cast<UINT>(size.cx), static_cast<UINT>(size.cy), 1};
    ctx->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, src, 0, &box);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;

    FILE* f = nullptr;
    bool ok = false;
    if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
        const DWORD rowBytes = size.cx * 4;
        BITMAPFILEHEADER fh{};
        BITMAPINFOHEADER ih{};
        ih.biSize = sizeof ih;
        ih.biWidth = size.cx;
        ih.biHeight = -size.cy;  // top-down
        ih.biPlanes = 1;
        ih.biBitCount = 32;
        ih.biCompression = BI_RGB;
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof fh + sizeof ih;
        fh.bfSize = fh.bfOffBits + rowBytes * size.cy;
        fwrite(&fh, sizeof fh, 1, f);
        fwrite(&ih, sizeof ih, 1, f);
        std::vector<unsigned char> row(rowBytes);
        for (LONG y = 0; y < size.cy; ++y) {
            std::memcpy(row.data(), static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch, rowBytes);
            if (rgba) {
                for (DWORD x = 0; x < rowBytes; x += 4) std::swap(row[x], row[x + 2]);
            }
            fwrite(row.data(), rowBytes, 1, f);
        }
        fclose(f);
        ok = true;
    }
    ctx->Unmap(staging.get(), 0);
    return ok;
}

}  // namespace pd
