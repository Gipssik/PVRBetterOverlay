#pragma once

// The toolbar that floats just below the screens:
//   [Games] [Theater] [Passthrough] [Keyboard] | [Screenshot] [Record] | [Calibrate] [Windows] [Widgets] [Settings]   14:32
//                                                                                                        L 80%  R 65%
// Icon buttons (Segoe Fluent Icons) with small labels; everything rarely used lives in the Settings sheet.
// Drawn with Direct2D into a quad layer, only when its state changes. Interaction (which hand, press/
// release) lives in the overlay; this class knows the layout, hit testing and drawing.

#include <string>

#include "uisurface.h"

namespace pd {

enum class PanelElement { None, Games, Theater, Passthrough, Keyboard, Screenshot, Record, Calibrate, Windows, Widgets, Settings };

enum class RecordUiState { Idle, Starting, Recording, Stopping, Saved, Failed };
enum class ShotUiState { Idle, Busy, Saved, Failed };

class Panel {
public:
    static constexpr int kWidth = 2300;
    static constexpr int kHeight = 220;

    struct State {
        PanelElement hover = PanelElement::None;
        PanelElement pressed = PanelElement::None;
        bool gamesOpen = false;
        bool settingsOpen = false;
        bool widgetsOpen = false;
        bool windowsOpen = false;
        bool theaterOn = false;
        bool passthroughOn = false;
        bool keyboardOpen = false;
        bool updateBadge = false;  // a new version is available (dot on Settings)
        RecordUiState record = RecordUiState::Idle;
        int recordSeconds = 0;
        ShotUiState shot = ShotUiState::Idle;
        std::wstring clock, clockSuffix;  // "9:41" and "PM", or "21:41" and nothing
        int battery[2] = {-1, -1};  // controller batteries in percent (left, right); -1 = not connected / unknown
        bool operator==(const State&) const = default;
    };

    // With a null session only the canvas is created (for previews without a headset).
    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    PanelElement hitTest(float u, float v) const;

    // Redraws and commits a new image if the state changed. Returns true once an image exists.
    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& state);
    void drawButton(PanelElement element, const State& s, const wchar_t* icon, const wchar_t* label, bool on);
    void drawRecordButton(const State& s);
    void drawStatus(const State& s);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_iconFormat;
    winrt::com_ptr<IDWriteTextFormat> m_labelFormat;
    winrt::com_ptr<IDWriteTextFormat> m_clockFormat;
    winrt::com_ptr<IDWriteTextFormat> m_batteryFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
