#pragma once

#include <windows.h>
#include <d3d11.h>

#include <string>

namespace pd {

// Reads back the top-left `size` region of a 32-bit texture and writes it as a BMP.
// rgba = true for RGBA textures (BMP wants BGRA).
bool saveTextureBmp(ID3D11Device* device, ID3D11DeviceContext* ctx, ID3D11Texture2D* src, SIZE size,
                    const std::wstring& path, bool rgba = false);

}  // namespace pd
