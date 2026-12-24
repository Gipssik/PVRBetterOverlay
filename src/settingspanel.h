#pragma once

// The "Settings" sheet that slides up above the toolbar, with its tabs in a sidebar on the left (it scrolls
// once they don't fit):
//   Display:   size and distance sliders, curved/flat, environment and its background, recenter, room setup, clock
//   Overlay:   hands-free mode (gaze and the headset's volume buttons), bringing the screens to you on show,
//              staying installed after Pimax Play updates (the repair task)
//   Shortcuts: keys, wheel and gamepad buttons for overlay actions (a keyboard key and an alternative each)
//   Headset:   speaker volume, Pimax brightness and local dimming
//   Quality: Pimax EVO profile (switch / save / revert / new), render quality, Quad Views, Center Rendering,
//            Smart Smoothing; plus the profile list and the new-profile name views
//   Audio:     Windows default output / input devices, and restoring the previous ones
//   Recording: Pimax Play's capture settings (resolution, aspect, eye, frame rate, bitrate, microphone,
//              watermark, screenshot eye and format), which recordings and screenshots follow
//   Updates:   version, GitHub release check, update now / skip, automatic checks
//   Tips:      how the controllers, the keyboard and the home button work
// and one page without the sidebar, a game's own Pimax settings (opened from the gear on a game tile).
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
    TabOverlay,
    TabShortcuts,
    TabRecording,
    Close,
    SizeSlider,
    DistanceSlider,
    Curved,
    Flat,
    Environment,
    BackgroundScenery,
    BackgroundPicture,
    BackgroundChoose,
    Clock12,
    Recenter,
    RoomSetup,
    HeadsetVolume,
    HeadsetMute,
    Brightness,
    LocalDimming,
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
    // Overlay
    HandsFree,
    ScreensToView,
    AutoRepair,
    // Recording: choices take an index
    RecResolution,
    RecAspect,
    RecEye,
    RecFps,
    RecBitrate,
    RecMic,
    RecWatermark,
    ShotEye,
    ShotFormat,
    // Shortcuts: index = row * 2 + column (0 keyboard, 1 alternative)
    ShortcutField,
    ShortcutClear,
};

struct SettingsHit {
    SettingsControl control = SettingsControl::None;
    int index = -1;
    bool operator==(const SettingsHit&) const = default;
};

enum class SettingsTab { Display, Overlay, Shortcuts, Headset, Quality, Audio, Recording, Updates, Tips, Game };
enum class QualityView { Main, Profiles, NewProfile };

class SettingsPanel {
public:
    static constexpr int kSidebarWidth = 340;   // the tabs, on the left
    static constexpr int kContentWidth = 1600;  // a tab's page, right of the sidebar
    static constexpr int kWidth = kSidebarWidth + kContentWidth;
    static constexpr int kHeight = 1000;

    // One row of the Shortcuts tab: the action, and what each column shows (empty = not set).
    struct ShortcutRow {
        std::wstring name;
        std::wstring keys[2];
        bool missing[2] = {};  // bound to a device that isn't plugged in
        bool operator==(const ShortcutRow&) const = default;
    };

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
        float tabScroll = 0;  // sidebar, pixels
        float tipsScroll = 0; // Tips page, pixels
        bool viveControllers = false;  // Tips names the wands' buttons
        float notesScroll = 0; // Updates tab release notes, pixels
        // Display
        bool theater = false;
        float size = 0.5f;  // slider positions 0..1
        std::wstring sizeText;
        float distance = 0.5f;
        std::wstring distanceText;
        bool curved = true;
        bool environment = true;
        bool pictureOn = false;  // the user's picture instead of the clouds
        bool choosingPicture = false;
        std::wstring pictureNote;
        bool pictureError = false;
        bool clock12 = false;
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
        // Overlay
        bool handsFree = false;
        bool handsFreeSupported = true;
        std::wstring handsFreeNote;           // why it can't be used, if it can't
        bool screensToView = false;
        bool autoRepair = true;
        bool autoRepairEnabled = true;        // the switch can be used
        std::wstring autoRepairNote;          // why not, or what it needs
        // Recording (Pimax Play's capture settings)
        Choice recResolution, recAspect, recEye, recFps, shotEye, shotFormat;
        float recBitrate = 0.5f;              // slider position
        std::wstring recBitrateText;
        bool recMic = true, recWatermark = false;
        std::wstring recordingNote;           // where the files go, or why the settings can't be saved
        bool recordingNoteWarn = false;
        // Shortcuts
        std::vector<ShortcutRow> shortcuts;
        int captureRow = -1, captureColumn = -1;  // waiting for a key / button there
        std::wstring shortcutNote;
        bool shortcutNoteWarn = false;
        bool operator==(const State&) const = default;
    };

    bool initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context);
    void shutdown();

    SettingsHit hitTest(float u, float v, const State& state) const;
    // Slider position 0..1 for a horizontal panel coordinate (all sliders share one track).
    float sliderValueAt(float u, SettingsTab tab) const;
    // How far the profile list scrolls (pixels).
    static float maxProfileScroll(size_t count);
    // How far the sidebar scrolls (pixels), and whether a panel coordinate is on it.
    static float maxTabScroll();
    // How far the Tips page scrolls (pixels; known once it has been drawn).
    float maxTipsScroll() const { return m_tipsMaxScroll; }
    // How far the release notes on the Updates tab scroll (pixels; known once drawn).
    float maxNotesScroll() const { return m_notesMaxScroll; }
    static bool onSidebar(float u, SettingsTab tab);
    static bool isSlider(SettingsControl control);

    bool update(const State& state);
    ID3D11Texture2D* drawPreview(const State& state);
    pvrTextureSwapChain chain() const { return m_surface.chain(); }
    ID3D11ShaderResourceView* srv() const { return m_surface.srv(); }

private:
    void draw(const State& s);
    void drawSidebar(const State& s);
    void drawOverlayTab(const State& s);
    void drawRecording(const State& s);
    void drawShortcuts(const State& s);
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
    void drawTips(const State& s);
    void drawDeviceList(float x, const wchar_t* title, const std::vector<std::wstring>& names, int selected,
                        SettingsControl control, const State& s);

    UiSurface m_surface;
    winrt::com_ptr<IDWriteTextFormat> m_tabFormat, m_labelFormat, m_valueFormat, m_buttonFormat, m_noteFormat, m_noteRightFormat,
        m_iconFormat, m_listFormat, m_titleFormat, m_paraFormat, m_headFormat, m_choiceFormat, m_fieldFormat, m_closeIconFormat,
        m_sideFormat, m_sideIconFormat, m_smallIconFormat, m_columnFormat;
    State m_drawn;
    bool m_hasImage = false;
    float m_tipsMaxScroll = 0;
    float m_notesMaxScroll = 0;
};

}  // namespace pd
