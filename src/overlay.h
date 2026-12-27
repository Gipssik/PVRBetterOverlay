#pragma once

#include <windows.h>
#include <d3d11.h>

#include <array>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "PVR_API.h"
#include "PVR_API_D3D.h"
#include "background.h"
#include "capture.h"
#include "eyelayer.h"
#include "fpsmeter.h"
#include "gamepose.h"
#include "input.h"
#include "models.h"
#include "gamespanel.h"
#include "games.h"
#include "audio.h"
#include "handsfree.h"
#include "hudpanel.h"
#include "inputwatcher.h"
#include "idle.h"
#include "keyboardpanel.h"
#include "keyinjector.h"
#include "panel.h"
#include "pickerpanel.h"
#include "quality.h"
#include "pimaxcapture.h"
#include "recorder.h"
#include "settings.h"
#include "settingspanel.h"
#include "swipegesture.h"
#include "swipetyper.h"
#include "system/batteryreader.h"
#include "system/systemsource.h"
#include "updater.h"
#include "noticepanel.h"
#include "windowhost.h"
#include "windowspanel.h"
#include "widgets/widgethost.h"
#include "widgets/widgetspanel.h"

namespace pd {

// Our replacement for Pimax's pi_overlay.exe: a PVR client that pi_server launches and keeps alive.
// It shows every Windows monitor as its own quad layer, arranged like Display Settings.
class Overlay {
public:
    Overlay();
    ~Overlay();

    bool initialize();
    int run();

private:
    struct Screen {
        MonitorInfo info;
        std::unique_ptr<GraphicsCapture> capture;
        pvrTextureSwapChain chain = nullptr;
        std::vector<winrt::com_ptr<ID3D11Texture2D>> buffers;
        int width = 0, height = 0;
        bool hasImage = false;
        int lastIndex = -1;  // swapchain buffer holding the newest frame
        // Mipmapped copy for drawing the screen into our own eye buffer (record mode only).
        winrt::com_ptr<ID3D11Texture2D> mipTex;
        winrt::com_ptr<ID3D11ShaderResourceView> mipSrv;
        bool mipDirty = true;
    };

    bool createDevice();
    void rebuildScreens(std::vector<MonitorInfo> monitors);
    void destroyScreens();
    bool monitorsChanged(const std::vector<MonitorInfo>& now) const;
    void copyFreshFrames();
    void updateMipCopies();
    bool ensureContentLayer();
    void recenter(const pvrPosef& head);                     // only the overlay
    void gameRecentered(const pvrPosef& head);              // the game recentered by itself: follow it
    void recenterRuntime(const pvrPosef& head, double now);  // the overlay, the game and SteamVR
    void handleSystemButton(const pvrInputState& input, const pvrTrackingState& tracking, double now);
    void watchVisibleApp(double now);
    void applyLayoutAdjust(const LayoutAdjust& adjust, float dt, double now);
    void updateIdle(double now, bool mounted);
    void runDevCommands(double now, const pvrPosef& head);
    void runDevCommand(const std::string& line, double now, const pvrPosef& head);
    void logStatusChanges(const pvrHmdStatus& status);
    void logButtonChanges(const pvrInputState& input);
    void checkTrackingStyle(double now);
    void updateControllerKinds(const pvrTrackingState& tracking, double now);
    void setControllerKind(int hand, ControllerKind kind);
    void readInput(pvrInputState& input);  // the runtime's input, as a Crystal controller would report it
    void setVisible(bool visible, const char* reason);
    bool wantEnvironment() const;
    bool wantComposited() const;
    bool wantPassthroughLayer() const;
    // The System widgets' data: frame rate, Pimax settings, session times (hardware has a thread of its own).
    void updateSystem(double now);
    sys::HeadsetStats headsetStats() const;
    void publishVisibility(bool force);
    PanelTarget placePanel(const PanelTarget& ideal, float dt);
    // Quad layers of one kind (widgets, windows) with an eye-buffer layer for those past the runtime's limit.
    struct LayerGroup {
        std::vector<QuadLayer> layers;
        std::vector<pvrLayerQuad> quads;
        EyeLayer eye;
        pvrLayerEyeFov eyeLayer{};
        bool ok = false, tried = false;
    };
    void pushLayerGroup(LayerGroup& group, const char* name, std::vector<const pvrLayerHeader*>& layerPtrs, size_t reserved,
                        const pvrPosef& head, double now);
    void buildPointerVisuals(std::vector<Ribbon>& ribbons, std::vector<Dot>& dots, std::vector<MeshDraw>& meshes) const;
    void pulse(int hand);

    // Shortcuts (Settings > Shortcuts): keys, wheel and gamepad buttons, read by m_inputs.
    void updateShortcuts(const pvrPosef& head, double now);
    void runShortcut(Shortcut shortcut, const pvrPosef& head);
    void updateInputWanted();
    // `plugin` empty: a row of Settings > Shortcuts; else of that plugin's Shortcuts tab.
    void shortcutFieldClicked(const std::string& plugin, int row, int column, double now);
    void clearShortcut(const std::string& plugin, int row, int column);
    std::array<InputCode, 2>* shortcutBinding(const std::string& plugin, int row);  // null: no such row
    std::wstring shortcutName(const std::string& plugin, int row) const;
    void runPluginShortcut(const std::string& plugin, size_t index, const pvrPosef& head);
    ShortcutRow shortcutRow(const std::wstring& name, const std::array<InputCode, 2>& codes, std::wstring& missing) const;
    std::wstring shortcutNoteText(const std::wstring& missing, bool& warn) const;
    void startShortcutCapture(const std::string& plugin, int row, int column, double now);
    void stopShortcutCapture();
    bool shortcutMatches(const InputCode& binding, const InputCode& pressed) const;

    // Hands-free mode: the gaze points, both volume buttons click / show and hide / hold down.
    void updateHandsFree(const pvrInputState& input, const pvrTrackingState& tracking, double now);
    void watchControllerUse(const pvrInputState& input, const pvrTrackingState& tracking, double now);
    // Turns the controllers' input into the gaze's: the head's pose and the volume buttons as the right hand.
    void applyGaze(pvrTrackingState& tracking, pvrInputState& input) const;
    // Volume indicator, and putting back the volume the volume buttons changed while used as one button.
    void updateVolume(double now);
    // The headset's volume buttons: Pimax's own overlay turns the volume with them, so this one does too.
    void updateHeadsetButtons(double now);
    void stepHeadsetVolume(int direction, double now);
    void pushHud(std::vector<const pvrLayerHeader*>& layerPtrs, const pvrPosef& head, double now);

    enum class Sheet { None, Games, Settings, Widgets, Windows, Picker };

    // Layout (normal vs theater)
    LayoutParams effectiveLayout() const;
    bool screenShown(size_t index) const;
    void setPrimaryWidth(float widthM, double now);
    void setDistance(float distanceM, double now);
    float sizeToSlider() const;
    float sliderToSize(float t) const;
    float distanceToSlider() const;
    void setTheater(bool on);

    // UI
    PanelTarget computePanelTarget(const std::vector<QuadPlacement>& placements, const std::vector<size_t>& shown) const;
    PanelTarget computeSheetTarget(const PanelTarget& toolbar) const;
    static std::pair<int, int> sheetPixels(Sheet sheet);  // canvas size of a sheet
    PanelTarget computeKeyboardTarget(const PanelTarget& toolbar) const;
    PanelTarget computeNoticeTarget(const PanelTarget& toolbar) const;
    void openSheet(Sheet sheet);
    void setKeyboardOpen(bool open);
    void updateUi(const PanelTarget& sheet, const pvrInputState& input, const pvrPosef& head, float dt, double now);
    // Swipe typing (Settings > Overlay). A letter key's press waits in m_swipe until it's a click, a hold or a swipe.
    bool canSwipeFrom(int key) const;
    void pressLetter(int hand, int key, double now);
    void takeSwipeResults(double now);
    // Before a key goes to Windows: adds the space a swiped word needs after it, deletes the whole word with Backspace.
    void beforeKey(int key);
    // The caret may be anywhere now: no spaces, no replacing.
    void forgetTyped();
    // `word` was typed after deleting a swiped one: remembers it if the swipe could have meant it.
    void learnFrom(const std::wstring& word);
    std::vector<std::wstring> swipeChoices() const;
    void pickSwipeChoice(size_t index, double now);
    void updateKeyboardInput(const PanelTarget& keyboard, const pvrInputState& input, double now);
    void activateSetting(const SettingsHit& hit, const pvrPosef& head, double now);
    Panel::State panelState() const;
    GamesPanel::State gamesState() const;
    SettingsPanel::State settingsState() const;
    // The background picture's file picker: opens over Settings and goes back there.
    void openPicker();
    void closePicker();
    void browse(const std::wstring& folder);
    void updatePicker();  // takes in a folder that was read
    void activatePicker(const PickerHit& hit);
    PickerPanel::State pickerState() const;
    KeyboardPanel::State keyboardState() const;
    bool updateBadge() const;

    // Actions and status
    void pollPassthrough(double now);
    void togglePassthrough();
    void launchRoomSetup();
    void toggleRecording();
    // Screenshots and recordings start only once frames have gone out with everything in our own eye buffer.
    void requestScreenshot();
    void requestRecording(const RecorderOptions& options);
    void startPendingCapture(double now);
    void setAudioDefault(bool output, int index);
    void restoreAudio();
    void refreshHeadsetVolume();
    void setSettingsTab(SettingsTab tab);
    // Settings > Recording: Pimax Play's capture settings (pimaxcapture.h), and the repair task's switch.
    void refreshCaptureSettings();
    CaptureSettings captureSettings();  // fresh from Play's file, for a capture about to start
    void changeCapture(const char* key, const std::string& rawValue);
    void activateRecordingSetting(const SettingsHit& hit);
    void setRecordBitrate(float sliderValue);  // while dragging; saved on release
    void fillRecordingState(SettingsPanel::State& s) const;
    void refreshRepairInfo();
    void fillRepairState(SettingsPanel::State& s) const;
    void setQualityView(QualityView view);
    void openGameSettings(size_t index);
    void onNameKey(uint16_t vk);
    void createProfileFromName();
    void chooseProfile(int index);

    // Widgets
    bool arranging() const;
    void updateGameExe();
    void setWidgetsView(WidgetsView view);
    void openPluginPage(const std::string& id, WidgetsTab tab);
    void activateWidgets(const WidgetsHit& hit);
    void createPresetFromName();
    WidgetsPanel::State widgetsState() const;
    void pushWidgetLayers(std::vector<const pvrLayerHeader*>& layerPtrs, size_t reserved, const pvrPosef& head, double now);

    // Windows shown in VR
    void updateWindows(double now, float dt, const Pose& head, bool headValid, const std::vector<QuadPlacement>& placements,
                       const std::vector<size_t>& shown, bool arrangingNow);
    void setWindowsView(WindowsView view);
    void activateWindows(const WindowsHit& hit);
    WindowsPanel::State windowsState() const;
    void openWindowPage(size_t window);
    void focusForInput(int window);
    void beforePointerInput(const HandRay& ray);
    // An administrator window is in front (or was clicked) and Windows drops our input: say so for a while.
    void noticeBlockedInput(HWND blocker, bool targetIsBlocker);
    void returnFocusToGame();

    pvrEnvHandle m_env = nullptr;
    pvrSessionHandle m_session = nullptr;
    winrt::com_ptr<ID3D11Device> m_device;
    winrt::com_ptr<ID3D11DeviceContext> m_context;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice m_winrtDevice{nullptr};

    std::vector<Screen> m_screens;
    Settings m_settings;
    std::wstring m_settingsPath;
    PointerInput m_pointer;
    EyeLayer m_eyeLayer;  // lasers, on top of the screens
    bool m_eyeLayerOk = false;
    EyeLayer m_envLayer;  // environment, behind the screens
    bool m_envLayerOk = false;
    // The user's picture: sharper than the clouds need, so a layer of its own, made when a picture is first shown.
    EyeLayer m_pictureLayer;
    bool m_pictureLayerTried = false, m_pictureLayerOk = false;
    Background m_background;
    bool wantPicture() const { return m_settings.backgroundOn && !m_settings.background.empty(); }
    void showPicture(bool on);
    bool clock12() const;
    // CAPTURE RULE. Pimax's undistorted mirror (what PimaxToolkit records and screenshots) misplaces quad
    // layers: in captures they come out shrunk and shifted, though they're right in the headset. So:
    //  - while capturing (record mode), every quad-like thing (screens, panels, windows, widgets, and anything
    //    added later) is drawn into one of our own eye-buffer layers instead of being submitted as a quad;
    //  - a capture starts only after a few frames went out that way (m_pendingShot / m_pendingRecord): the
    //    toolkit grabs the mirror at once, and the first switch creates big buffers and takes a while.
    //  - captures Pimax Play starts itself (m_captureWatch) switch record mode on as soon as they're noticed
    //    (within half a second; their first moments may still show the misplaced quads).
    // See pushLayerGroup and the record-mode branch of the frame loop.
    EyeLayer m_contentLayer;
    bool m_contentLayerOk = false;
    bool m_contentLayerTried = false;
    bool m_recordMode = false;
    int m_recordModeFrames = 0;  // frames in a row submitted in record mode
    bool m_pendingShot = false;
    std::optional<RecorderOptions> m_pendingRecord;
    double m_pendingSince = -1;
    double m_nextDevCheck = 0;
    double m_testRecordStopAt = 0;
    bool m_devAwake = false;  // dev command: keep the screen on
    bool m_devHideControllers = false;
    bool m_devQuietShot = false;  // last screenshot came from a dev command: don't show its progress
    bool m_devShortcutsDemo = false;            // Shortcuts tab shows sample shortcuts (not saved)
    float m_devRingInner = -1, m_devRingOuter = 0;  // hands-free rings shown as if held (inner < 0: off)
    int m_devVolume = -1;                        // the volume indicator shown with this percent (-1: off)

    // Passthrough (Pimax "VST"): shown by pi_vst.exe, switched by the runtime.
    bool m_passthroughOn = false;
    int m_vstToggleValue = 0;
    int m_vstSupport = -2, m_vstShow = -2, m_vstLayer = -2;  // last values read (-2 = never)
    double m_nextPassthroughPoll = 0;

    HANDLE m_roomSetupProcess = nullptr;  // PVRGuardian.exe, while running
    Panel m_panel;
    bool m_panelOk = false;
    int m_panelHand = -1;  // hand holding a panel press / slider drag
    PanelElement m_panelPressed = PanelElement::None;
    PanelTarget m_panelShown;  // where the panel actually is (frozen while pressed, then glides)
    bool m_panelPlaced = false;

    // Sheets above the toolbar (one at a time; they share position and size).
    Sheet m_sheet = Sheet::None;       // what's open (or opening)
    Sheet m_sheetShown = Sheet::None;  // what's drawn, including while sliding closed
    float m_sheetAnim = 0;             // 0 closed .. 1 open
    int m_sheetHand = -1;              // hand holding a press / slider drag on the sheet
    SettingsHit m_sheetPressed;        // for Games: index = tile (or kClose)

    GamesPanel m_gamesPanel;
    bool m_gamesPanelOk = false;
    GameLibrary m_games;           // games, and the thread Pimax's service is called on
    std::vector<Game> m_gameList;  // snapshot used for drawing and hit testing
    uint64_t m_gameListVersion = 0;
    float m_gamesScroll = 0;       // pixels

    PickerPanel m_pickerPanel;
    bool m_pickerPanelOk = false;
    FileBrowser m_browser;
    PickerHit m_pickerPressed;
    int m_pickerSelected = -1;  // entry
    float m_pickerScroll = 0, m_pickerPlaceScroll = 0;  // pixels
    double m_pickerReadSince = 0;

    SettingsPanel m_settingsPanel;
    bool m_settingsPanelOk = false;
    SettingsTab m_settingsTab = SettingsTab::Display;
    CaptureSettings m_capture;
    bool m_captureLoaded = false, m_captureFound = false, m_captureSaveFailed = false;
    struct RepairInfo {
        bool installed = false;      // install.ps1 left its record
        bool task = false;           // ...with the repair task
        bool followsSwitch = false;  // the installed repair.ps1 reads auto_repair
    } m_repair;
    float m_tabScroll = 0;   // Settings sidebar
    float m_tipsScroll = 0;  // Settings > Tips
    float m_notesScroll = 0; // Settings > Updates, the release notes
    AudioDevices m_audio;
    double m_nextAudioRefresh = 0;
    HeadsetVolume m_headsetVolume;
    double m_nextVolumeRefresh = 0;

    // Pimax settings, EVO profiles and per-game settings (Headset and Quality tabs, a game's page).
    QualitySettings m_quality{m_games};
    double m_nextQualityRefresh = 0;
    QualityView m_qualityView = QualityView::Main;
    float m_profileScroll = 0;
    std::string m_confirmProfileId;  // waiting for "switch anyway" (unsaved changes)
    std::string m_deleteProfileId;   // waiting for "delete"
    std::wstring m_newName;          // new profile name, typed on the virtual keyboard
    std::wstring m_newNameNote;
    bool m_newNameError = false;
    bool m_captureCaps = false;
    bool m_keyboardForName = false;  // the keyboard was opened for the name (close it after)
    bool m_nameForPreset = false;    // the name being typed is a widget preset's (else a profile's)
    std::wstring m_gameSettingsId, m_gameSettingsName;

    // Widgets over games, and the Plugins sheet that sets them up and arranges them.
    widgets::WidgetHost m_widgets;
    bool m_widgetsOk = false;
    WidgetsPanel m_widgetsPanel;
    bool m_widgetsPanelOk = false;
    WidgetsTab m_widgetsTab = WidgetsTab::Widgets;
    WidgetsView m_widgetsView = WidgetsView::Plugins;
    std::string m_pluginPage;  // the plugin whose page is open (or was last)
    WidgetsHit m_widgetsPressed;
    size_t m_widgetPage = 0;  // entry shown on the widget page
    float m_widgetsScroll = 0;
    int m_deletePreset = -1;
    bool m_removeConfirm = false;
    std::vector<std::wstring> m_importPaths;
    std::wstring m_widgetsMessage;
    bool m_widgetsMessageError = false;
    LayerGroup m_widgetGroup;
    uint32_t m_gameExePid = 0;
    std::wstring m_gameExe;  // lower-case exe name of the game in front

    // Desktop windows shown in VR on their own, and the Windows sheet.
    WindowHost m_windows;
    bool m_windowsOk = false;
    WindowsPanel m_windowsPanel;
    bool m_windowsPanelOk = false;
    WindowsTab m_windowsTab = WindowsTab::Added;
    WindowsView m_windowsView = WindowsView::List;
    WindowsHit m_windowsPressed;
    size_t m_windowPage = 0;  // entry shown on the window page
    float m_windowsScroll = 0;
    std::wstring m_windowsMessage;
    bool m_windowsMessageError = false;
    double m_nextOpenWindowsRefresh = 0;
    LayerGroup m_windowGroup;
    // In a game, the window that had the keyboard before a click went to a window in VR: it gets it back when
    // the overlay hides.
    HWND m_focusReturn = nullptr;

    // Notice above the toolbar (Windows blocking our input, ...), shown until m_noticeUntil.
    NoticePanel m_notice;
    bool m_noticeOk = false;
    NoticePanel::State m_noticeState;
    double m_noticeUntil = 0;
    double m_frameNow = 0;

    // Virtual keyboard below the toolbar.
    KeyboardPanel m_keyboardPanel;
    bool m_keyboardPanelOk = false;
    bool m_keyboardOpen = false;
    float m_keyboardAnim = 0;  // 0 closed .. 1 open
    KeyInjector m_keys;
    SwipeTyper m_swipeTyper;
    SwipeGesture m_swipe[2];
    AutoSpace m_autoSpace;
    struct Swiped {
        std::wstring typed;               // empty = none
        std::vector<std::wstring> words;  // everything the swipe could be, best first
    };
    Swiped m_swiped;             // the word just typed: can be replaced, and Backspace deletes it whole
    Swiped m_rejected;           // a word just deleted that way
    std::wstring m_offeredWord;  // typed key by key and not in the word list: "Add"
    double m_choicesUntil = 0;
    HWND m_typedWindow = nullptr;  // where all that went
    double m_keyPressedAt[2] = {};
    bool m_stickDown[2] = {};
    uintptr_t m_keyboardLayout = 0;  // foreground window's input language (HKL), for the labels
    bool m_capsOn = false;
    double m_nextKeyboardLayoutCheck = 0;

    // GitHub releases (Settings > Updates).
    Updater m_updater;
    bool m_updateConfirmed = false;

    bool m_theater = false;
    // Base stations track the headset and controllers. Only then is the runtime asked what the hands hold, and
    // only then do the screens follow the head once when its position is found.
    bool m_lighthouse = false;
    bool m_trackingStyleKnown = false;
    int m_trackingStyleAsks = 0;
    double m_nextTrackingStyleAsk = 0;
    ControllerModel m_controllers[2];
    ControllerKind m_controllerKind[2] = {ControllerKind::Unknown, ControllerKind::Unknown};
    ControllerAdapter m_controllerAdapter[2];
    bool m_controllerAsked[2] = {};       // the runtime was asked what this hand holds since it was last picked up
    double m_controllerSeenAt[2] = {-1, -1};  // last tracked
    int m_controllerAsks[2] = {};
    double m_nextControllerAsk[2] = {};
    bool m_rawTriggerDown[2] = {};

    Recorder m_recorder;
    Screenshotter m_screenshot;
    CaptureWatch m_captureWatch;  // Pimax Play's own recordings, replays and screenshots

    int m_publishedComposited = -1;  // last show_overlay value sent

    // System widgets: what they show, and where it comes from.
    sys::SystemSource m_system;
    RateMeter m_loopFrames;  // our own frame loop, when pi_server reports no frame rate
    long long m_loopFrameCount = 0;
    float m_refreshHz = 0;
    double m_nextFpsSample = 0, m_nextFpsLog = 0, m_nextRefreshRead = 0, m_nextGpuLoadRead = 0, m_nextHeadsetRefresh = 0;
    double m_sessionStart = -1;  // the headset was put on (or woke from idle); -1 while it's off
    double m_gameStart = -1;     // the game in front came to the front
    uint32_t m_sessionGamePid = 0;
    std::wstring m_gameName;     // the game in front, as its exe describes itself
    std::wstring m_hmdName;
    // Controller batteries next to the toolbar clock, from Pimax Play's log (never from the runtime).
    sys::BatteryReader m_batteries;


    bool m_wasMounted = false;
    bool m_needsMountRecenter = false;
    double m_reanchorUntil = 0;  // after a runtime recenter: anchor to the head until then (0 = off)

    // Screen off after a while without headset motion (Pimax's overlay did this; pi_server doesn't).
    IdleMonitor m_idle;
    double m_nextIdleSample = 0;
    double m_nextIdleConfigRead = 0;

    // The cockpit of the game in front, in tracking space (gamepose.h): the tracking origin until the game
    // recenters by itself. By process, so another app in front for a moment doesn't lose it.
    std::map<uint32_t, Pose> m_gamePoses;
    GameRecenterMath m_gameRecenterMath = GameRecenterMath::Standard;

    Pose m_anchor;
    bool m_anchorValid = false;
    // Where the screens, toolbar and sheets are: the recentered pose, or where you looked when the overlay last
    // showed with "Screens to you" on.
    Pose m_screensAnchor;
    Pose m_lastHead;  // head pose of the latest frame
    bool m_lastHeadValid = false;

    // Shortcuts.
    InputWatcher m_inputs;
    std::string m_capturePlugin;                  // whose row (empty: ours)
    int m_captureRow = -1, m_captureColumn = -1;  // waiting for a key / button for this field
    double m_captureUntil = 0;
    std::wstring m_shortcutNote;
    bool m_shortcutNoteWarn = false;
    double m_shortcutNoteUntil = 0;
    bool m_widgetsHidden = false;  // a shortcut hid all widgets (until it shows them again)
    bool m_pinnedHidden = false;   // ...or the windows pinned over games

    // Hands-free mode.
    HandsFreeButton m_handsFreeButton;
    int m_hmdButtons = 0;  // the runtime's "hmd_buttons": power 1, volume up 2, volume down 4
    bool m_gazeActive = false;
    enum class GazeTrigger { Up, Click, Held };
    GazeTrigger m_gazeTrigger = GazeTrigger::Up;
    double m_holdSince = -1;
    double m_lastControllerUse = -1e9, m_lastHandsFreeUse = -1e9;
    Quat m_handRef[2];
    Vec3 m_handRefPos[2];
    bool m_handRefValid[2] = {};
    // The volume buttons also change the volume: what it was before they went down, to put back.
    float m_volumeBeforeButtons = -1;  // the volume when a volume button went down (none held before); -1: none held
    bool m_volumeInHeadset = false;    // "support_hmd_volume_adjust": the headset turns its own volume
    bool m_volumeCombo = false;        // both held for hands-free: no volume steps until both are let go
    int m_volumePending = 0;           // a press's first step, waiting a moment in case it's the hands-free combo
    double m_volumePendingAt = 0, m_volumeRepeatAt = 0;
    uint64_t m_volumeChanges = 0;     // HeadsetVolume::externalChanges() seen so far
    double m_nextVolumeWatch = 0;

    // Head-locked indicators: hands-free's rings and the volume.
    HudPanel m_hud;
    bool m_hudOk = false;
    LayerGroup m_hudGroup;
    double m_volumeHudUntil = 0;
    HudPanel::Volume m_volumeHud;
    bool m_anchorHadPosition = false;  // the head's position was tracked when the anchor was set
    bool m_headPositionTracked = false;
    bool m_visible = true;  // screens, panel and lasers (home button toggles this)

    bool m_systemDown[2] = {};
    double m_systemDownAt[2] = {};
    bool m_systemLongFired[2] = {};

    uint32_t m_visiblePid = 0;     // pvrPerfStats::VisibleProcessId
    int m_activeClientPid = 0;     // "active_client_pid" config, what Pimax's overlay watches
    uint32_t m_otherAppPid = 0;    // a game (any client but us) is in front, from either signal
    double m_nextVisibleCheck = 0;
    double m_settingsDirtyAt = -1;
    pvrHmdStatus m_lastStatus{};
    uint32_t m_lastButtons[2] = {};
};

}  // namespace pd
