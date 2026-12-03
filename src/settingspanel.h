#pragma once

// The "Settings" sheet that slides up above the toolbar, with five tabs:
//   Display: size and distance sliders, curved/flat, environment, recenter, room setup
//   Headset: speaker volume, Pimax brightness, render quality, Smart Smoothing, foveated rendering
//   Audio:   Windows default output / input devices, and restoring the previous ones
//   Updates: version, GitHub release check, update now / skip, automatic checks
//   Tips:    how the controllers, the keyboard and the home button work
// The overlay owns all values; this class lays out, hit tests and draws.

#include <string>
#include <vector>

#include "uisurface.h"

namespace pd {

enum class SettingsControl {
    None,
    TabDisplay,
    TabHeadset,
    TabAudio,
    TabUpdates,
    TabTips,
    Close,
    SizeSlider,
    DistanceSlider,
    Curved,
    Flat,
    Environment,
    Recenter,
    RoomSetup,
    HeadsetVolume,
    HeadsetMute,
    Brightness,
    Quality,
    SmartSmoothing,
    Foveated,
    AudioOutput,  // index = device
    AudioInput,   // index = device
    AudioRestore,
    UpdateCheck,
    UpdateInstall,
    UpdateSkip,
    UpdateOpenPage,
    UpdateAuto,
};

struct SettingsHit {
    SettingsControl control = SettingsControl::None;
    int index = -1;
    bool operator==(const SettingsHit&) const = default;
};

enum class SettingsTab { Display, Headset, Audio, Updates, Tips };

class SettingsPanel {
public:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 1000;

    struct State {
        SettingsTab tab = SettingsTab::Display;
        SettingsHit hover, pressed;
        // Display
        bool theater = false;
        float size = 0.5f;  // slider positions 0..1
        std::wstring sizeText;
        float distance = 0.5f;
        std::wstring distanceText;
        bool curved = true;
        bool environment = true;
        // Headset
        bool volumeValid = false;
        float volume = 0.5f;
        std::wstring volumeText;
        bool muted = false;
        std::wstring volumeNote;  // which device the slider controls
        bool headsetValid = false;
        float brightness = 0.5f;
        std::wstring brightnessText;
        float quality = 0.5f;
        std::wstring qualityText;
        bool smartSmoothing = false;
        bool foveated = false;
        // Audio
        std::vector<std::wstring> outputs, inputs;
        int defaultOutput = -1, defaultInput = -1;
        bool canRestore = false;
        std::wstring restoreText;
        // Updates
        std::wstring version;                 // running version, "0.2.0"
        std::wstring updateLine;              // status: up to date / available / downloading / error
        int updateTone = 0;                   // 0 neutral, 1 highlight (new version), 2 error
        std::wstring notesTitle;
        std::vector<std::wstring> updateNotes;
        int updateProgress = -1;              // download percent, -1 = no bar
        bool updateAvailable = false;
        bool updateCanInstall = false;        // "Update now" (else "Open download page")
        bool updateSkipped = false;
        bool updateBusy = false;              // checking / downloading / installing
        bool updateAuto = true;
        std::wstring updateNote;              // why updates can't install from the headset
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    SettingsHit hitTest(float u, float v, const State& state) const;
    // Slider position 0..1 for a horizontal panel coordinate (all sliders share one track).
    float sliderValueAt(float u) const;

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);
    void drawTab(SettingsControl control, const wchar_t* label, bool active, const State& s);
    void drawSlider(float y, SettingsControl control, const wchar_t* label, float value, const std::wstring& text,
                    const State& s);
    void drawToggle(float y, SettingsControl control, const wchar_t* label, bool on, const State& s,
                    const wchar_t* note = nullptr);
    void drawButton(const D2D1_RECT_F& r, SettingsControl control, const wchar_t* icon, const wchar_t* label,
                    bool on, const State& s, int index = -1);
    void drawUpdates(const State& s);
    void drawTips();
    void drawDeviceList(float x, const wchar_t* title, const std::vector<std::wstring>& names, int selected,
                        SettingsControl control, const State& s);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_tabFormat, m_labelFormat, m_valueFormat, m_buttonFormat, m_noteFormat,
        m_iconFormat, m_listFormat, m_titleFormat, m_paraFormat, m_headFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
