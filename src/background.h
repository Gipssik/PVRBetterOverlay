#pragma once

// The user's own picture behind the screens, in place of the cloud scenery.
//
// Choosing opens Windows' file dialog (it shows on the desktop, so on the screens in VR). The picture is copied
// into the overlay's folder, so the original can move or go. Reading and decoding happen on worker threads; only
// the upload runs on the render thread.

#include <d3d11.h>

#include <memory>
#include <string>

#include <winrt/base.h>

namespace pd {

class Background {
public:
    Background();
    ~Background();

    void choose();                          // opens the dialog (does nothing while one is open)
    void load(const std::wstring& fileName);  // a file in the overlay's folder
    void unload();

    // Once per frame. True when a picture was chosen and copied: `fileName` is what to load and remember.
    bool poll(ID3D11Device* device, ID3D11DeviceContext* context, std::wstring& fileName);

    ID3D11ShaderResourceView* srv() const { return m_srv.get(); }
    int width() const { return m_width; }
    int height() const { return m_height; }
    bool choosing() const;
    const std::wstring& message() const { return m_message; }  // why the last picture didn't work

private:
    struct Shared;  // outlives this object while a dialog is open
    std::shared_ptr<Shared> m_shared;
    winrt::com_ptr<ID3D11ShaderResourceView> m_srv;
    int m_width = 0, m_height = 0;
    unsigned m_generation = 0;
    std::wstring m_message;
};

}  // namespace pd
