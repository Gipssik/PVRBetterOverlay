#pragma once

// The file picker the overlay draws itself, in place of Windows' dialog (which would open on the desktop):
// places and drives on the left, the folder's path with Up above its folders and pictures, Open and Cancel below.
// A click opens a folder or selects a picture; clicking the selected picture again opens it, like a double click.
// The overlay owns all values; this class lays out, hit tests and draws (like WindowsPanel).

#include <string>
#include <vector>

#include "filebrowser.h"
#include "uisurface.h"

namespace pd {

enum class PickerControl {
    None,
    Place,  // index = place
    Up,
    Entry,  // index = entry of the listing
    Open,
    Cancel,
};

struct PickerHit {
    PickerControl control = PickerControl::None;
    int index = -1;
    bool operator==(const PickerHit&) const = default;
};

class PickerPanel {
public:
    static constexpr int kSidebarWidth = 340;  // as wide as the Settings sheet and its sidebar
    static constexpr int kWidth = 1940;
    static constexpr int kHeight = 1000;

    // The listing and the places are passed along instead: a folder can hold thousands of pictures.
    struct State {
        uint64_t version = 0;  // FileBrowser::version()
        PickerHit hover, pressed;
        std::wstring folder;
        bool loading = false;   // another folder is being read: the rows are still the last one's
        bool slow = false;      // ...and it's taking a while, so say so
        int selected = -1;      // entry
        float scroll = 0;       // pixels, the list
        float placeScroll = 0;  // pixels, the sidebar
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    PickerHit hitTest(float u, float v, const State& state, const FileListing& listing, const std::vector<FilePlace>& places) const;
    static float maxScroll(size_t entries);
    static float maxPlaceScroll(size_t places);
    static bool onSidebar(float u) { return u * kWidth < kSidebarWidth; }

    bool update(const State& state, const FileListing& listing, const std::vector<FilePlace>& places);
    ID3D11Texture2D* drawPreview(const State& state, const FileListing& listing, const std::vector<FilePlace>& places);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s, const FileListing& listing, const std::vector<FilePlace>& places);
    void drawSidebar(const State& s, const std::vector<FilePlace>& places);
    void drawList(const State& s, const FileListing& listing);
    void drawButton(const D2D1_RECT_F& r, PickerControl control, const wchar_t* icon, const wchar_t* label, bool on, const State& s,
                    bool enabled);
    void drawScrollbar(float x, float top, float bottom, float scroll, float maxScroll);
    void drawText(const std::wstring& text, const D2D1_RECT_F& r, IDWriteTextFormat* format, const D2D1_COLOR_F& color);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_pathFormat, m_sideFormat, m_sideIconFormat, m_listFormat, m_detailFormat, m_iconFormat,
        m_buttonFormat, m_messageFormat, m_noteFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
