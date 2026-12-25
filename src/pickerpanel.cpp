#include "pickerpanel.h"

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace pd {

namespace {
// Layout in canvas pixels, on the Settings sheet's grid.
constexpr float kSideTop = 28, kSideBottom = PickerPanel::kHeight - 28.0f, kSideLeft = 24,
                kSideRight = PickerPanel::kSidebarWidth - 16.0f, kSidePitch = 92, kSideItemH = 84;
constexpr float kLeft = PickerPanel::kSidebarWidth + 40.0f, kRight = PickerPanel::kWidth - 40.0f;
constexpr D2D1_RECT_F kUpRect{kLeft, 28, kLeft + 170, 108};
constexpr D2D1_RECT_F kPathRect{kLeft + 200, 28, kRight - 20, 108};
constexpr float kListTop = 145, kListBottom = 845, kPitch = 78, kRowH = 70;
constexpr float kDetailW = 440;
constexpr D2D1_RECT_F kCancelRect{kRight - 260, 878, kRight, 968};
constexpr D2D1_RECT_F kOpenRect{kRight - 540, 878, kRight - 280, 968};
constexpr D2D1_RECT_F kNoteRect{kLeft + 20, 873, kRight - 570, 973};

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.92f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kTextOff{0.62f, 0.66f, 0.74f, 0.45f};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kFolder{1.0f, 0.80f, 0.45f, 1};

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }
D2D1_COLOR_F accent(float alpha) { return {kAccent.r, kAccent.g, kAccent.b, alpha}; }

D2D1_RECT_F placeRect(int i, float scroll) {
    const float top = kSideTop + i * kSidePitch - scroll;
    return {kSideLeft, top, kSideRight, top + kSideItemH};
}
D2D1_RECT_F entryRect(int i, float scroll) {
    const float top = kListTop + i * kPitch - scroll;
    return {kLeft, top, kRight, top + kRowH};
}
// Which of `count` rows, `pitch` apart, is at `y`: worked out, not searched, since a folder can be huge.
int rowAt(float y, float top, float pitch, float height, float scroll, size_t count) {
    const float offset = y - top + scroll;
    const float row = std::floor(offset / pitch);
    if (row < 0 || row >= static_cast<float>(count) || offset - row * pitch > height) return -1;
    return static_cast<int>(row);
}

const wchar_t* placeIcon(FilePlace::Kind kind) {
    switch (kind) {
        case FilePlace::Kind::Pictures: return L"\uE8B9";   // Picture
        case FilePlace::Kind::Desktop: return L"\uE7F4";    // TVMonitor
        case FilePlace::Kind::Downloads: return L"\uE896";  // Download
        case FilePlace::Kind::Removable: return L"\uE88E";  // USB
        case FilePlace::Kind::Network: return L"\uE968";    // Network
        case FilePlace::Kind::Drive: break;
    }
    return L"\uEDA2";  // HardDrive
}

bool canOpen(const PickerPanel::State& s, const FileListing& listing) {
    return !s.loading && s.selected >= 0 && s.selected < static_cast<int>(listing.entries.size());
}
}  // namespace

bool PickerPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_pathFormat = m_surface.makeTextFormat(36, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_sideFormat = m_surface.makeTextFormat(34, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_sideIconFormat = m_surface.makeIconFormat(36);
    m_listFormat = m_surface.makeTextFormat(34, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_detailFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_iconFormat = m_surface.makeIconFormat(36);
    m_buttonFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_messageFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_noteFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_noteFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    for (IDWriteTextFormat* f : {m_pathFormat.get(), m_sideFormat.get(), m_listFormat.get(), m_detailFormat.get()}) {
        // A long path loses its middle, so the folder it's in stays readable; names lose their end.
        const bool path = f == m_pathFormat.get();
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, path ? static_cast<UINT32>(L'\\') : 0u, path ? 1u : 0u};
        winrt::com_ptr<IDWriteInlineObject> ellipsis;
        m_surface.dwrite()->CreateEllipsisTrimmingSign(f, ellipsis.put());
        f->SetTrimming(&trimming, ellipsis.get());
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    return true;
}

void PickerPanel::shutdown() { m_surface.shutdown(); }

float PickerPanel::maxScroll(size_t entries) {
    return std::max(0.0f, static_cast<float>(entries) * kPitch - (kPitch - kRowH) - (kListBottom - kListTop));
}

float PickerPanel::maxPlaceScroll(size_t places) {
    return std::max(0.0f, static_cast<float>(places) * kSidePitch - (kSidePitch - kSideItemH) - (kSideBottom - kSideTop));
}

PickerHit PickerPanel::hitTest(float u, float v, const State& s, const FileListing& listing,
                               const std::vector<FilePlace>& places) const {
    const float x = u * kWidth, y = v * kHeight;
    if (onSidebar(u)) {
        if (x < kSideLeft || x > kSideRight || y < kSideTop || y > kSideBottom) return {};
        const int i = rowAt(y, kSideTop, kSidePitch, kSideItemH, s.placeScroll, places.size());
        return i < 0 ? PickerHit{} : PickerHit{PickerControl::Place, i};
    }
    if (inside(kCancelRect, x, y)) return {PickerControl::Cancel};
    if (canOpen(s, listing) && inside(kOpenRect, x, y)) return {PickerControl::Open};
    if (!parentFolder(s.folder).empty() && inside(kUpRect, x, y)) return {PickerControl::Up};
    if (s.loading || x < kLeft || x > kRight || y < kListTop || y > kListBottom) return {};
    const int i = rowAt(y, kListTop, kPitch, kRowH, s.scroll, listing.entries.size());
    return i < 0 ? PickerHit{} : PickerHit{PickerControl::Entry, i};
}

// ---- Drawing ---------------------------------------------------------------------------------------------

void PickerPanel::drawText(const std::wstring& text, const D2D1_RECT_F& r, IDWriteTextFormat* format, const D2D1_COLOR_F& color) {
    if (text.empty()) return;
    m_surface.brush()->SetColor(color);
    m_surface.d2d()->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, r, m_surface.brush(),
                              D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void PickerPanel::drawButton(const D2D1_RECT_F& r, PickerControl control, const wchar_t* icon, const wchar_t* label, bool on,
                             const State& s, bool enabled) {
    auto* brush = m_surface.brush();
    const bool hover = enabled && s.hover.control == control, pressed = enabled && s.pressed.control == control;
    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.08f};
    if (on) fill = accent(hover ? 0.55f : 0.42f);
    if (pressed) fill = accent(0.65f);
    if (!enabled) fill = {1, 1, 1, 0.04f};
    brush->SetColor(fill);
    m_surface.d2d()->FillRoundedRectangle({r, 22, 22}, brush);
    const D2D1_COLOR_F color = enabled ? kText : kTextOff;
    D2D1_RECT_F text = r;
    if (icon) {
        drawText(icon, {r.left + 20, r.top, r.left + 70, r.bottom}, m_iconFormat.get(), color);
        text.left += 60;
    }
    drawText(label, text, m_buttonFormat.get(), color);
}

void PickerPanel::drawScrollbar(float x, float top, float bottom, float scroll, float maxScroll) {
    if (maxScroll <= 0) return;
    const float view = bottom - top, track = view - 12;
    const float thumb = std::max(60.0f, track * view / (view + maxScroll));
    const float y = top + 6 + (track - thumb) * (std::clamp(scroll, 0.0f, maxScroll) / maxScroll);
    m_surface.brush()->SetColor({1, 1, 1, 0.25f});
    m_surface.d2d()->FillRoundedRectangle({{x, y, x + 8, y + thumb}, 4, 4}, m_surface.brush());
}

void PickerPanel::drawSidebar(const State& s, const std::vector<FilePlace>& places) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    // A lighter strip: the sheet's own rounded shape, cut off at the sidebar's edge.
    d2d->PushAxisAlignedClip({0, 0, static_cast<float>(kSidebarWidth), static_cast<float>(kHeight)}, D2D1_ANTIALIAS_MODE_ALIASED);
    brush->SetColor({1, 1, 1, 0.035f});
    d2d->FillRoundedRectangle({{3, 3, kWidth - 3.0f, kHeight - 3.0f}, 37, 37}, brush);
    d2d->PopAxisAlignedClip();
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({kSidebarWidth - 1.5f, 40, kSidebarWidth + 1.5f, kHeight - 40.0f}, brush);

    const int current = placeOf(places, s.folder);
    d2d->PushAxisAlignedClip({0, kSideTop, static_cast<float>(kSidebarWidth), kSideBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(places.size()); ++i) {
        const D2D1_RECT_F r = placeRect(i, s.placeScroll);
        if (r.bottom < kSideTop || r.top > kSideBottom) continue;
        const PickerHit self{PickerControl::Place, i};
        const bool active = i == current, hover = s.hover == self, pressed = s.pressed == self;
        if (active || hover || pressed) {
            brush->SetColor(pressed ? accent(0.5f) : active ? accent(hover ? 0.36f : 0.28f) : D2D1_COLOR_F{1, 1, 1, 0.10f});
            d2d->FillRoundedRectangle({r, 22, 22}, brush);
        }
        const D2D1_COLOR_F color = active ? kText : kTextDim;
        drawText(placeIcon(places[i].kind), {r.left + 14, r.top, r.left + 74, r.bottom}, m_sideIconFormat.get(), color);
        drawText(places[i].label, {r.left + 88, r.top, r.right - 10, r.bottom}, m_sideFormat.get(), color);
    }
    d2d->PopAxisAlignedClip();
    drawScrollbar(kSidebarWidth - 13.0f, kSideTop, kSideBottom, s.placeScroll, maxPlaceScroll(places.size()));
}

void PickerPanel::drawList(const State& s, const FileListing& listing) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const std::wstring message = s.slow                     ? L"Reading the folder…"
                                 : listing.failed           ? L"This folder can't be opened."
                                 : listing.entries.empty() ? L"No folders or pictures here."
                                                            : L"";
    if (!message.empty()) {
        drawText(message, {kLeft, kListTop, kRight, kListBottom}, m_messageFormat.get(), kTextDim);
        return;
    }
    const int count = static_cast<int>(listing.entries.size());
    const int first = std::max(0, static_cast<int>(s.scroll / kPitch));
    const int last = std::min(count, static_cast<int>((s.scroll + kListBottom - kListTop) / kPitch) + 1);
    d2d->PushAxisAlignedClip({kLeft, kListTop, kRight, kListBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = first; i < last; ++i) {
        const FileEntry& e = listing.entries[i];
        const D2D1_RECT_F r = entryRect(i, s.scroll);
        const PickerHit self{PickerControl::Entry, i};
        const bool selected = i == s.selected, hover = s.hover == self, pressed = s.pressed == self;
        if (selected || hover || pressed) {
            brush->SetColor(pressed ? accent(0.5f) : selected ? accent(hover ? 0.42f : 0.32f) : D2D1_COLOR_F{1, 1, 1, 0.08f});
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        drawText(e.folder ? L"\uE8B7" : L"\uE8B9", {r.left + 14, r.top, r.left + 74, r.bottom}, m_iconFormat.get(),  // Folder, Picture
                 e.folder ? kFolder : kTextDim);
        const float textRight = r.right - 30 - (e.folder ? 0 : kDetailW);
        drawText(e.name, {r.left + 90, r.top, textRight, r.bottom}, m_listFormat.get(), kText);
        drawText(e.detail, {textRight + 20, r.top, r.right - 30, r.bottom}, m_detailFormat.get(), kTextDim);
    }
    d2d->PopAxisAlignedClip();
    drawScrollbar(kRight + 12, kListTop, kListBottom, s.scroll, maxScroll(listing.entries.size()));
}

void PickerPanel::draw(const State& s, const FileListing& listing, const std::vector<FilePlace>& places) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();
    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);
    drawSidebar(s, places);

    drawButton(kUpRect, PickerControl::Up, L"\uE74A", L"Up", false, s, !parentFolder(s.folder).empty());
    drawText(s.folder, kPathRect, m_pathFormat.get(), kText);
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({kLeft, 128, kRight, 131}, brush);

    drawList(s, listing);

    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({kLeft, 858, kRight, 861}, brush);
    const bool open = canOpen(s, listing);
    if (open) {
        drawText(listing.entries[s.selected].name, kNoteRect, m_listFormat.get(), kText);
    } else {
        drawText(L"Pick a picture for the background. A 360° panorama (twice as wide as high) surrounds you.", kNoteRect,
                 m_noteFormat.get(), kTextDim);
    }
    drawButton(kOpenRect, PickerControl::Open, nullptr, L"Open", open, s, open);
    drawButton(kCancelRect, PickerControl::Cancel, nullptr, L"Cancel", false, s, true);
}

bool PickerPanel::update(const State& state, const FileListing& listing, const std::vector<FilePlace>& places) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state, listing, places);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* PickerPanel::drawPreview(const State& state, const FileListing& listing, const std::vector<FilePlace>& places) {
    draw(state, listing, places);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
