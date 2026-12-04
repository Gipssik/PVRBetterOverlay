#include "gamespanel.h"

#include <algorithm>
#include <cwchar>

#include "log.h"

namespace pd {

namespace {
// Layout in canvas pixels.
constexpr int kColumns = 3;
constexpr float kGridLeft = 40, kGridTop = 130;
constexpr float kTileW = 480, kTileH = 225;  // Steam library headers are 460x215
constexpr float kColPitch = 520, kRowPitch = 300;
constexpr float kNameHeight = 56;
constexpr float kViewTop = 115, kViewBottom = GamesPanel::kHeight - 24;
constexpr D2D1_RECT_F kTitleRect{50, 20, 900, 105};
constexpr D2D1_RECT_F kCloseRect{1480, 23, 1560, 103};

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.92f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

D2D1_RECT_F tileRect(size_t index, float scroll) {
    const float x = kGridLeft + static_cast<float>(index % kColumns) * kColPitch;
    const float y = kGridTop + static_cast<float>(index / kColumns) * kRowPitch - scroll;
    return {x, y, x + kTileW, y + kTileH};
}

D2D1_RECT_F gearRect(const D2D1_RECT_F& tile) { return {tile.right - 84, tile.top + 10, tile.right - 10, tile.top + 84}; }
}  // namespace

bool GamesPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_titleFormat = m_surface.makeTextFormat(56, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_nameFormat = m_surface.makeTextFormat(36, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_messageFormat = m_surface.makeTextFormat(44, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_iconFormat = m_surface.makeIconFormat(36);
    m_closeIconFormat = m_surface.makeIconFormat(34);

    // Long names end in "…" instead of running into the next tile.
    winrt::com_ptr<IDWriteInlineObject> ellipsis;
    m_surface.dwrite()->CreateEllipsisTrimmingSign(m_nameFormat.get(), ellipsis.put());
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    m_nameFormat->SetTrimming(&trimming, ellipsis.get());
    return true;
}

void GamesPanel::shutdown() {
    m_covers.clear();
    m_surface.shutdown();
}

float GamesPanel::maxScroll(size_t gameCount) const {
    const size_t rows = (gameCount + kColumns - 1) / kColumns;
    const float content = kGridTop + rows * kRowPitch;
    return std::max(0.0f, content - kViewBottom);
}

int GamesPanel::hitTest(float u, float v, float scroll, size_t gameCount) const {
    const float x = u * kWidth, y = v * kHeight;
    if (inside(kCloseRect, x, y)) return kClose;
    if (y < kViewTop || y > kViewBottom) return kNone;
    for (size_t i = 0; i < gameCount; ++i) {
        D2D1_RECT_F r = tileRect(i, scroll);
        if (inside(gearRect(r), x, y)) return kGear - static_cast<int>(i);
        r.bottom += kNameHeight;  // the name belongs to the tile too
        if (inside(r, x, y)) return static_cast<int>(i);
    }
    return kNone;
}

ID2D1Bitmap* GamesPanel::cover(const Game& game) {
    if (game.coverPath.empty()) return nullptr;
    auto it = m_covers.find(game.coverPath);
    if (it != m_covers.end()) return it->second.get();

    winrt::com_ptr<ID2D1Bitmap> bitmap;
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    winrt::com_ptr<IWICFormatConverter> converter;
    auto* wic = m_surface.wic();
    if (SUCCEEDED(wic->CreateDecoderFromFilename(game.coverPath.c_str(), nullptr, GENERIC_READ,
                                                 WICDecodeMetadataCacheOnDemand, decoder.put())) &&
        SUCCEEDED(decoder->GetFrame(0, frame.put())) && SUCCEEDED(wic->CreateFormatConverter(converter.put())) &&
        SUCCEEDED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                        WICBitmapPaletteTypeCustom))) {
        m_surface.d2d()->CreateBitmapFromWicBitmap(converter.get(), nullptr, bitmap.put());
    }
    if (!bitmap) LOG("games: cannot decode cover %ls", game.coverPath.c_str());
    return m_covers.emplace(game.coverPath, bitmap).first->second.get();
}

void GamesPanel::draw(const State& s, const std::vector<Game>& games) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();

    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);

    brush->SetColor(kText);
    d2d->DrawText(L"Games", 5, m_titleFormat.get(), kTitleRect, brush);

    brush->SetColor(D2D1_COLOR_F{1, 1, 1, s.pressed == kClose ? 0.3f : (s.hover == kClose ? 0.16f : 0.08f)});
    d2d->FillRoundedRectangle({kCloseRect, 24, 24}, brush);
    brush->SetColor(kText);
    d2d->DrawText(L"\uE711", 1, m_closeIconFormat.get(), kCloseRect, brush);  // Cancel (X)

    if (games.empty()) {
        const wchar_t* message = s.loading ? L"Loading games…" : L"No VR games found in Pimax Play";
        brush->SetColor(kTextDim);
        d2d->DrawText(message, static_cast<UINT32>(wcslen(message)), m_messageFormat.get(),
                      {0, kViewTop, static_cast<float>(kWidth), kViewBottom}, brush);
    }

    d2d->PushAxisAlignedClip({0, kViewTop, static_cast<float>(kWidth), kViewBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = 0; i < games.size(); ++i) {
        const D2D1_RECT_F r = tileRect(i, s.scroll);
        if (r.bottom + kNameHeight < kViewTop || r.top > kViewBottom) continue;
        const bool hover = s.hover == static_cast<int>(i);
        const bool pressed = s.pressed == static_cast<int>(i);
        const D2D1_ROUNDED_RECT rounded{r, 18, 18};

        if (ID2D1Bitmap* bmp = cover(games[i])) {
            // Aspect-fill the tile.
            const D2D1_SIZE_F bs = bmp->GetSize();
            const float scale = std::max(kTileW / bs.width, kTileH / bs.height);
            const float ox = r.left + (kTileW - bs.width * scale) / 2, oy = r.top + (kTileH - bs.height * scale) / 2;
            winrt::com_ptr<ID2D1BitmapBrush> bb;
            const D2D1_BITMAP_BRUSH_PROPERTIES props{D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                                     D2D1_BITMAP_INTERPOLATION_MODE_LINEAR};
            if (SUCCEEDED(d2d->CreateBitmapBrush(bmp, props, bb.put()))) {
                bb->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(ox, oy));
                d2d->FillRoundedRectangle(rounded, bb.get());
            }
        } else {
            brush->SetColor(D2D1_COLOR_F{1, 1, 1, 0.07f});
            d2d->FillRoundedRectangle(rounded, brush);
            brush->SetColor(kTextDim);
            d2d->DrawText(games[i].name.c_str(), static_cast<UINT32>(games[i].name.size()), m_messageFormat.get(), r, brush);
        }
        if (pressed) {
            brush->SetColor(D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.35f});
            d2d->FillRoundedRectangle(rounded, brush);
        }
        if (hover || pressed) {
            brush->SetColor(pressed ? kAccent : D2D1_COLOR_F{1, 1, 1, 0.95f});
            d2d->DrawRoundedRectangle(rounded, brush, 6);
        }

        // Gear: the game's Pimax settings.
        const int gear = kGear - static_cast<int>(i);
        const D2D1_RECT_F g = gearRect(r);
        const bool gearHover = s.hover == gear, gearPressed = s.pressed == gear;
        brush->SetColor(gearPressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.9f}
                                    : D2D1_COLOR_F{0.05f, 0.06f, 0.08f, gearHover ? 0.92f : 0.66f});
        d2d->FillEllipse({{(g.left + g.right) / 2, (g.top + g.bottom) / 2}, (g.right - g.left) / 2, (g.bottom - g.top) / 2}, brush);
        brush->SetColor(gearHover || gearPressed ? kText : D2D1_COLOR_F{kText.r, kText.g, kText.b, 0.8f});
        d2d->DrawText(L"\uE713", 1, m_iconFormat.get(), g, brush);  // Settings

        brush->SetColor(hover || gearHover ? kText : kTextDim);
        d2d->DrawText(games[i].name.c_str(), static_cast<UINT32>(games[i].name.size()), m_nameFormat.get(),
                      {r.left + 4, r.bottom + 4, r.right - 4, r.bottom + kNameHeight}, brush);
    }
    d2d->PopAxisAlignedClip();

    // Scrollbar when the grid doesn't fit.
    const float maxS = maxScroll(games.size());
    if (maxS > 0) {
        const float trackTop = kViewTop + 10, trackBottom = kViewBottom - 10;
        const float viewFraction = (kViewBottom - kViewTop) / (kViewBottom - kViewTop + maxS);
        const float thumb = std::max(60.0f, (trackBottom - trackTop) * viewFraction);
        const float y = trackTop + (trackBottom - trackTop - thumb) * (s.scroll / maxS);
        brush->SetColor(D2D1_COLOR_F{1, 1, 1, 0.25f});
        d2d->FillRoundedRectangle({{kWidth - 22.0f, y, kWidth - 12.0f, y + thumb}, 5, 5}, brush);
    }
}

bool GamesPanel::update(const State& state, const std::vector<Game>& games) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state, games);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* GamesPanel::drawPreview(const State& state, const std::vector<Game>& games) {
    draw(state, games);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
