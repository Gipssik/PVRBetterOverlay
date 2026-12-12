#include "noticepanel.h"

namespace pd {

namespace {
const D2D1_COLOR_F kBackground{0.10f, 0.09f, 0.07f, 0.95f};
const D2D1_COLOR_F kBorder{1.0f, 0.75f, 0.30f, 0.55f};
const D2D1_COLOR_F kWarn{1.0f, 0.75f, 0.30f, 1};
const D2D1_COLOR_F kText{0.95f, 0.95f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.72f, 0.74f, 0.80f, 1};
}  // namespace

bool NoticePanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_titleFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_detailFormat = m_surface.makeTextFormat(29, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_iconFormat = m_surface.makeIconFormat(56);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    winrt::com_ptr<IDWriteInlineObject> ellipsis;
    m_surface.dwrite()->CreateEllipsisTrimmingSign(m_titleFormat.get(), ellipsis.put());
    m_titleFormat->SetTrimming(&trimming, ellipsis.get());
    m_titleFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    m_detailFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    m_detailFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    return true;
}

void NoticePanel::shutdown() { m_surface.shutdown(); }

void NoticePanel::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();
    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 32, 32}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{2, 2, kWidth - 2.0f, kHeight - 2.0f}, 30, 30}, brush, 4);
    auto text = [&](const std::wstring& t, const D2D1_RECT_F& r, IDWriteTextFormat* f, const D2D1_COLOR_F& c) {
        brush->SetColor(c);
        d2d->DrawText(t.c_str(), static_cast<UINT32>(t.size()), f, r, brush);
    };
    text(L"", {30, 0, 130, kHeight}, m_iconFormat.get(), kWarn);  // Warning
    text(s.title, {150, 22, kWidth - 40.0f, 72}, m_titleFormat.get(), kText);
    text(s.detail, {150, 76, kWidth - 40.0f, kHeight - 10.0f}, m_detailFormat.get(), kTextDim);
}

bool NoticePanel::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* NoticePanel::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
