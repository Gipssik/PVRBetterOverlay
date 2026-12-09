#pragma once

// The "Settings" sheet that slides up above the toolbar, with six tabs:
//   Display: size and distance sliders, curved/flat, environment, recenter, room setup
//   Headset: speaker volume, Pimax brightness and local dimming, the FPS counter
//   Quality: Pimax EVO profile (switch / save / revert / new), render quality, Quad Views, Center Rendering,
//            Smart Smoothing; plus the profile list and the new-profile name views
//   Audio:   Windows default output / input devices, and restoring the previous ones
//   Updates: version, GitHub release check, update now / skip, automatic checks
//   Tips:    how the controllers, the keyboard and the home button work
// and one page without a tab, a game's own Pimax settings (opened from the gear on a game tile).
// The overlay owns all values; this class lays out, hit tests and draws.

#include <string>
#include <vector>

#include "uisurface.h"

namespace pd {

enum class SettingsControl {
    None,
    TabDisplay,
    TabHeadset,
    TabQuality,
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
    LocalDimming,
    FpsCounter,
    FpsCorner,  // index = corner
    FpsSize,    // index = size
    // Quality tab
    ProfileOpen,     // the profile button: opens the list
    ProfileSave,
    ProfileRevert,
    ProfileNew,
    ProfileBack,     // list -> main
    ProfileItem,     // index = profile
    ProfileDelete,   // index = profile (trash icon)
    ProfileConfirm,  // switch despite unsaved changes / delete
    ProfileCancel,
    NameChip,        // index = suggestion
    NameCreate,
    NameCancel,
    RenderRate,
    QuadViews,        // index = option
    CenterRendering,  // index = option
    SmartSmoothing,
    // A game's settings
    GameBack,
    GameRender,      // index = option
    GameRenderRate,
    GameQuadViews,
    GameCenterRendering,
    GameSmoothing,
    GameHalfRate,
    GameReset,
    GamePlay,
    // Audio, Updates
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

enum class SettingsTab { Display, Headset, Quality, Audio, Updates, Tips, Game };
enum class QualityView { Main, Profiles, NewProfile };

class SettingsPanel {
public:
    static constexpr int kWidth = 1600;
    static constexpr int kHeight = 1000;

    // A row of choices (Quad Views levels...): labels, which one is on (-1 = none), and whether it can be used.
    struct Choice {
        std::vector<std::wstring> labels;
        int selected = -1;
        bool enabled = true;
        bool operator==(const Choice&) const = default;
    };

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
        bool pimaxValid = false;  // Pimax's service answered
        bool pimaxLoaded = false;
        float brightness = 0.5f;
        std::wstring brightnessText;
        bool dimmingSupported = false;
        bool dimmingLocked = false;
        float dimming = 1.0f;
        std::wstring dimmingText, dimmingNote;
        std::wstring headsetNote;  // where these settings are saved
        bool fpsCounter = false;
        Choice fpsCorner, fpsSize;
        // Quality
        QualityView qualityView = QualityView::Main;
        bool profilesAvailable = false;
        std::wstring profileTitle;
        bool profileModified = false;
        bool profileIsDefault = false;
        bool profileBusy = false;
        std::wstring profileMessage;
        bool profileMessageError = false;
        std::vector<std::wstring> profileTitles;
        int currentProfile = -1;
        float profileScroll = 0;      // pixels
        int confirmProfile = -1;      // waiting for "switch anyway"
        int deleteProfile = -1;       // waiting for "delete"
        std::vector<bool> profileDeletable;  // not Default, not the active one (as in EVO)
        std::wstring newName;
        bool caret = true;
        std::wstring newNameNote;
        bool newNameError = false;
        std::vector<std::wstring> nameChips;
        float renderRate = 0.5f;      // slider position
        std::wstring renderText;
        Choice quad, center;
        std::wstring quadNote, centerNote;
        bool aswAvailable = true;
        bool smartSmoothing = false;
        std::wstring qualityNote;
        // A game's settings
        std::wstring gameName;
        bool gameLoaded = false;
        Choice gameRender, gameQuad, gameCenter;
        bool gameCustomRate = false;
        float gameRenderRate = 0.5f;  // slider position
        std::wstring gameRenderText;
        bool gameSmoothing = false, gameHalfRate = false, gameAswAvailable = true;
        std::wstring gameNote;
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
    // How far the profile list scrolls (pixels).
    static float maxProfileScroll(size_t count);
    static bool isSlider(SettingsControl control);

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);
    void drawTab(const D2D1_RECT_F& r, SettingsControl control, const wchar_t* label, bool active, const State& s);
    void drawSlider(float y, SettingsControl control, const wchar_t* label, float value, const std::wstring& text,
                    const State& s, bool enabled = true);
    void drawToggle(float y, SettingsControl control, const wchar_t* label, bool on, const State& s,
                    const wchar_t* note = nullptr, bool enabled = true);
    void drawButton(const D2D1_RECT_F& r, SettingsControl control, const wchar_t* icon, const wchar_t* label,
                    bool on, const State& s, int index = -1, bool enabled = true);
    void drawChoice(float y, SettingsControl control, const wchar_t* label, const Choice& choice, const State& s);
    void drawNote(const D2D1_RECT_F& r, const std::wstring& text, const D2D1_COLOR_F& color);
    void drawHeadset(const State& s);
    void drawQuality(const State& s);
    void drawProfiles(const State& s);
    void drawNewProfile(const State& s);
    void drawGame(const State& s);
    void drawUpdates(const State& s);
    void drawTips();
    void drawDeviceList(float x, const wchar_t* title, const std::vector<std::wstring>& names, int selected,
                        SettingsControl control, const State& s);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_tabFormat, m_labelFormat, m_valueFormat, m_buttonFormat, m_noteFormat,
        m_iconFormat, m_listFormat, m_titleFormat, m_paraFormat, m_headFormat, m_choiceFormat, m_fieldFormat, m_closeIconFormat;
    State m_drawn;
    bool m_hasImage = false;
};

}  // namespace pd
