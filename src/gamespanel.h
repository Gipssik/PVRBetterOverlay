#pragma once

// The "Games" sheet that slides up above the toolbar: a scrollable 3-column grid of cover tiles.
// Clicking a tile launches the game through Pimax's service (see GameLibrary); the gear in a tile's corner
// opens the game's Pimax settings.

#include <string>
#include <unordered_map>
#include <vector>

#include "games.h"
#include "uisurface.h"

namespace pd {

class GamesPanel {
public:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 1000;
    static constexpr int kNone = -1;
    static constexpr int kClose = -2;
    // Hit codes for a tile's gear button: kGear - index.
    static constexpr int kGear = -1000;
    static bool isGear(int hit) { return hit <= kGear; }
    static int gearTile(int hit) { return kGear - hit; }

    struct State {
        uint64_t gamesVersion = 0;
        bool loading = false;
        int hover = kNone;    // tile index, a gear code, kClose or kNone
        int pressed = kNone;
        float scroll = 0;     // pixels
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    int hitTest(float u, float v, float scroll, size_t gameCount) const;
    float maxScroll(size_t gameCount) const;

    // Redraws if the state changed. Returns true once an image exists.
    bool update(const State& state, const std::vector<Game>& games);
    ID3D11Texture2D* drawPreview(const State& state, const std::vector<Game>& games);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& state, const std::vector<Game>& games);
    ID2D1Bitmap* cover(const Game& game);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_titleFormat;
    winrt::com_ptr<IDWriteTextFormat> m_nameFormat;
    winrt::com_ptr<IDWriteTextFormat> m_messageFormat;
    winrt::com_ptr<IDWriteTextFormat> m_iconFormat, m_closeIconFormat;
    std::unordered_map<std::wstring, winrt::com_ptr<ID2D1Bitmap>> m_covers;  // by cover path; null = unreadable
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
