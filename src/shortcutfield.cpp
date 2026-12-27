#include "shortcutfield.h"

#include <cwchar>

namespace pd {

namespace {
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kTextOff{0.62f, 0.66f, 0.74f, 0.45f};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kHighlight{0.55f, 0.76f, 1.0f, 1};
const D2D1_COLOR_F kError{1.0f, 0.55f, 0.50f, 1};
}  // namespace

void drawShortcutField(UiSurface& surface, const D2D1_RECT_F& field, const ShortcutRow& row, int column,
                       const ShortcutFieldLook& look, IDWriteTextFormat* format, IDWriteTextFormat* icon) {
    auto* d2d = surface.d2d();
    auto* brush = surface.brush();
    const std::wstring& key = row.keys[column];
    D2D1_COLOR_F fill{1, 1, 1, look.hover ? 0.13f : 0.06f};
    if (look.capturing) fill = {kAccent.r, kAccent.g, kAccent.b, 0.22f};
    if (look.pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.45f};
    brush->SetColor(fill);
    d2d->FillRoundedRectangle({field, 16, 16}, brush);
    if (look.capturing) {
        brush->SetColor(kAccent);
        d2d->DrawRoundedRectangle({{field.left + 1.5f, field.top + 1.5f, field.right - 1.5f, field.bottom - 1.5f}, 15, 15}, brush, 3);
    }
    const D2D1_RECT_F text{field.left + 22, field.top, field.right - (!key.empty() && !look.capturing ? 70 : 18), field.bottom};
    if (look.capturing) {
        const wchar_t* prompt = column == 0 ? L"Press a key…" : L"Press a key or button…";
        brush->SetColor(kHighlight);
        d2d->DrawText(prompt, static_cast<UINT32>(wcslen(prompt)), format, text, brush);
    } else if (!key.empty()) {
        brush->SetColor(row.missing[column] ? kTextDim : kText);
        d2d->DrawText(key.c_str(), static_cast<UINT32>(key.size()), format, text, brush);
        const D2D1_RECT_F x = shortcutClear(field);
        if (look.clearHover || look.clearPressed) {
            brush->SetColor(look.clearPressed ? D2D1_COLOR_F{kError.r, kError.g, kError.b, 0.45f} : D2D1_COLOR_F{1, 1, 1, 0.14f});
            d2d->FillRoundedRectangle({x, 12, 12}, brush);
        }
        brush->SetColor(look.clearHover || look.clearPressed ? kText : kTextDim);
        d2d->DrawText(L"\uE711", 1, icon, x, brush);  // Cancel (X)
    } else {
        brush->SetColor(kTextOff);
        d2d->DrawText(L"Not set", 7, format, text, brush);
    }
}

void drawShortcutHeader(UiSurface& surface, const D2D1_RECT_F& keyboard, const D2D1_RECT_F& alternative, IDWriteTextFormat* format) {
    auto* brush = surface.brush();
    brush->SetColor(kTextDim);
    surface.d2d()->DrawText(L"Keyboard", 8, format, keyboard, brush);
    // "Alternative" with what it takes, smaller.
    winrt::com_ptr<IDWriteTextLayout> layout;
    const std::wstring text = L"Alternative  key, wheel or gamepad";
    surface.dwrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, alternative.right - alternative.left,
                                       alternative.bottom - alternative.top, layout.put());
    layout->SetFontSize(24, {12, static_cast<UINT32>(text.size()) - 12});
    layout->SetFontWeight(DWRITE_FONT_WEIGHT_NORMAL, {12, static_cast<UINT32>(text.size()) - 12});
    surface.d2d()->DrawTextLayout({alternative.left, alternative.top}, layout.get(), brush);
}

}  // namespace pd
