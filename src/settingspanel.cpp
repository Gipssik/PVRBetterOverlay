#include "settingspanel.h"

#include <algorithm>
#include <cwchar>
#include <utility>
#include <vector>

namespace pd {

namespace {
// Layout in canvas pixels. A tab's page is laid out in its own coordinates (0..kContentWidth), drawn right of the
// sidebar; a game's page has no sidebar and is centered instead.
constexpr float kContentW = static_cast<float>(SettingsPanel::kContentWidth);
constexpr float kSideTop = 28, kSideBottom = SettingsPanel::kHeight - 28.0f, kSideLeft = 24,
                kSideRight = SettingsPanel::kSidebarWidth - 16.0f, kSidePitch = 92, kSideItemH = 84;
struct TabInfo {
    SettingsControl control;
    SettingsTab tab;
    const wchar_t* label;
    const wchar_t* icon;  // Segoe Fluent Icons
};
constexpr TabInfo kTabs[] = {
    {SettingsControl::TabDisplay, SettingsTab::Display, L"Display", L"\uE7F4"},        // TVMonitor
    {SettingsControl::TabOverlay, SettingsTab::Overlay, L"Overlay", L"\uE890"},        // View
    {SettingsControl::TabShortcuts, SettingsTab::Shortcuts, L"Shortcuts", L"\uE765"},  // KeyboardClassic
    {SettingsControl::TabHeadset, SettingsTab::Headset, L"Headset", L"\uE7F6"},        // Headphone
    {SettingsControl::TabQuality, SettingsTab::Quality, L"Quality", L"\uE9E9"},        // Equalizer
    {SettingsControl::TabAudio, SettingsTab::Audio, L"Audio", L"\uE767"},              // Volume
    {SettingsControl::TabRecording, SettingsTab::Recording, L"Recording", L"\uE714"},  // Video
    {SettingsControl::TabUpdates, SettingsTab::Updates, L"Updates", L"\uE895"},        // Sync
    {SettingsControl::TabTips, SettingsTab::Tips, L"Tips", L"\uE82F"},                 // Lightbulb
};
constexpr int kTabCount = static_cast<int>(std::size(kTabs));
constexpr D2D1_RECT_F kCloseRect{1480, 28, 1560, 108};
constexpr D2D1_RECT_F kPageTitle{60, 28, 1400, 108};
constexpr float kLabelLeft = 60, kTrackLeft = 470, kTrackRight = 1310, kValueRight = 1540;
constexpr float kRowH = 110;
constexpr float kRow[] = {190, 310, 430, 550, 670};
constexpr float kToggleW = 120, kToggleH = 64;
constexpr float kChoiceH = 72, kChoiceGap = 8;

D2D1_RECT_F tabRect(int i, float scroll) {
    const float top = kSideTop + i * kSidePitch - scroll;
    return {kSideLeft, top, kSideRight, top + kSideItemH};
}

// Where a tab's page starts on the canvas.
float contentLeft(SettingsTab tab) {
    return tab == SettingsTab::Game ? (SettingsPanel::kWidth - kContentW) / 2 : static_cast<float>(SettingsPanel::kSidebarWidth);
}

// Overlay tab rows.
constexpr float kOvHandsFree = 200, kOvScreens = 520, kOvRepair = 790;
constexpr D2D1_RECT_F kOvHandsFreeText{470, 250, 1540, 470};
constexpr D2D1_RECT_F kOvScreensText{470, 570, 1540, 700};
constexpr D2D1_RECT_F kOvRepairText{470, 840, 1540, 980};

// Recording tab: nine rows, closer together than elsewhere.
constexpr float kRecRow[] = {178, 270, 362, 454, 546, 638, 730, 822, 914};
constexpr float kRecPitch = 92;
constexpr D2D1_RECT_F kRecNote{560, 28, 1450, 108};
D2D1_RECT_F recToggleRow(float y) { return {kLabelLeft - 20, y - kRecPitch / 2, kValueRight + 20, y + kRecPitch / 2}; }

// Shortcuts tab: action name, then the keyboard and the alternative column.
constexpr float kScHeaderTop = 145, kScHeaderBottom = 200, kScTop = 212, kScPitch = 76, kScRowH = 64;
constexpr float kScNameLeft = 60, kScFieldLeft[2] = {560, 950}, kScFieldRight[2] = {930, 1540};
constexpr D2D1_RECT_F kScNote{60, 905, 1540, 980};
D2D1_RECT_F shortcutField(int row, int column) {
    const float top = kScTop + row * kScPitch;
    return {kScFieldLeft[column], top, kScFieldRight[column], top + kScRowH};
}
D2D1_RECT_F shortcutClear(const D2D1_RECT_F& field) { return {field.right - 62, field.top + 6, field.right - 6, field.bottom - 6}; }

// Display tab buttons.
constexpr D2D1_RECT_F kCurvedRect{470, 400, 730, 460};
constexpr D2D1_RECT_F kFlatRect{745, 400, 1005, 460};
constexpr D2D1_RECT_F kRecenterRect{60, 760, 480, 900};
constexpr D2D1_RECT_F kRoomSetupRect{500, 760, 920, 900};
constexpr D2D1_RECT_F kClockRect{940, 760, 1540, 900};
constexpr D2D1_RECT_F kSceneryRect{470, 625, 730, 685};
constexpr D2D1_RECT_F kPictureRect{745, 625, 1005, 685};
constexpr D2D1_RECT_F kChooseRect{1020, 625, 1540, 685};
constexpr D2D1_RECT_F kPictureNoteRect{470, 692, 1540, 740};

// Headset tab rows.
constexpr float kHsVolume = 190, kHsBrightness = 340, kHsDimming = 480;
constexpr D2D1_RECT_F kMuteRect{330, kHsVolume - 40, 420, kHsVolume + 40};
constexpr D2D1_RECT_F kHeadsetNoteRect{60, 860, 1540, 960};

// Quality tab.
constexpr float kProfileRow = 200;
constexpr D2D1_RECT_F kProfileButton{470, 160, 1000, 240};
constexpr D2D1_RECT_F kSaveRect{1015, 160, 1185, 240};
constexpr D2D1_RECT_F kRevertRect{1195, 160, 1365, 240};
constexpr D2D1_RECT_F kNewRect{1375, 160, 1540, 240};
constexpr D2D1_RECT_F kStatusRect{470, 248, 1540, 296};
constexpr float kQRender = 380, kQQuad = 505, kQCenter = 640, kQSmoothing = 770;
constexpr D2D1_RECT_F kQualityNoteRect{60, 850, 1540, 980};

// Profile list.
constexpr D2D1_RECT_F kListBack{60, 160, 300, 240};
constexpr D2D1_RECT_F kListTitle{330, 160, 1000, 240};
constexpr D2D1_RECT_F kListNew{1180, 160, 1540, 240};
constexpr D2D1_RECT_F kConfirmText{60, 150, 1050, 250};
constexpr D2D1_RECT_F kConfirmRect{1080, 160, 1300, 240};
constexpr D2D1_RECT_F kConfirmCancel{1320, 160, 1540, 240};
constexpr float kPlTop = 275, kPlBottom = 975, kPlPitch = 86, kPlRowH = 76;

// New profile.
constexpr D2D1_RECT_F kNewTitle{60, 150, 1000, 250};
constexpr D2D1_RECT_F kFieldRect{60, 270, 1540, 370};
constexpr D2D1_RECT_F kFieldNote{60, 382, 1540, 425};
constexpr D2D1_RECT_F kChipsLabel{60, 455, 1540, 500};
constexpr float kChipTop = 510, kChipPitchY = 95, kChipH = 80, kChipPitchX = 500, kChipW = 480;
constexpr int kMaxChips = 6;
constexpr D2D1_RECT_F kCreateRect{60, 840, 480, 940};
constexpr D2D1_RECT_F kCancelRect{500, 840, 920, 940};
constexpr D2D1_RECT_F kCreateNote{950, 835, 1540, 945};

// A game's settings.
constexpr D2D1_RECT_F kGameBack{40, 28, 290, 108};
constexpr D2D1_RECT_F kGameTitle{320, 28, 1400, 108};
constexpr float kGRender = 200, kGRate = 310, kGQuad = 410, kGCenter = 520, kGSmooth = 650, kGHalf = 760;
constexpr D2D1_RECT_F kResetRect{60, 840, 440, 940};
constexpr D2D1_RECT_F kPlayRect{460, 840, 840, 940};
constexpr D2D1_RECT_F kGameNote{870, 835, 1540, 945};

// Audio tab.
constexpr float kListLeft[2] = {50, 815}, kListW = 735, kListTop = 190, kItemH = 76;
constexpr int kMaxItems = 7;
constexpr D2D1_RECT_F kRestoreRect{50, 840, 560, 950};

// Updates tab.
constexpr D2D1_RECT_F kVersionRect{60, 150, 1540, 215};
constexpr D2D1_RECT_F kUpdateLineRect{60, 220, 1540, 290};
constexpr float kProgressY = 318;
constexpr D2D1_RECT_F kUpdateNoteRect{60, 295, 1540, 345};
// The notes list below the title scrolls when it is taller than the space above the buttons.
constexpr float kNotesTop = 365, kNotesListTop = kNotesTop + 60, kNotesListBottom = 725, kNotesLineGap = 8;
constexpr float kUpdateButtonsTop = 745, kUpdateButtonsBottom = 840, kUpdateButtonW = 440, kUpdateButtonGap = 20;
constexpr float kUpdateAutoRow = 910;

const D2D1_COLOR_F kBackground{0.07f, 0.08f, 0.11f, 0.92f};
const D2D1_COLOR_F kBorder{1, 1, 1, 0.08f};
const D2D1_COLOR_F kText{0.93f, 0.94f, 0.97f, 1};
const D2D1_COLOR_F kTextDim{0.62f, 0.66f, 0.74f, 1};
const D2D1_COLOR_F kTextOff{0.62f, 0.66f, 0.74f, 0.45f};
const D2D1_COLOR_F kAccent{0.36f, 0.62f, 1.0f, 1};
const D2D1_COLOR_F kHighlight{0.55f, 0.76f, 1.0f, 1};
const D2D1_COLOR_F kWarn{1.0f, 0.80f, 0.45f, 1};
const D2D1_COLOR_F kError{1.0f, 0.55f, 0.50f, 1};

bool inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; }

D2D1_RECT_F rowRect(float y) { return {kLabelLeft - 20, y - kRowH / 2, kValueRight + 20, y + kRowH / 2}; }
D2D1_RECT_F toggleRect(float y) { return {kTrackLeft, y - kToggleH / 2, kTrackLeft + kToggleW, y + kToggleH / 2}; }
D2D1_RECT_F choiceRect(float y, int i, int count) {
    const float w = (kValueRight - kTrackLeft - kChoiceGap * (count - 1)) / count;
    const float left = kTrackLeft + i * (w + kChoiceGap);
    return {left, y - kChoiceH / 2, left + w, y + kChoiceH / 2};
}
D2D1_RECT_F profileRow(int i, float scroll) {
    const float top = kPlTop + i * kPlPitch - scroll;
    return {kLabelLeft, top, kValueRight, top + kPlRowH};
}
D2D1_RECT_F trashRect(const D2D1_RECT_F& row) { return {row.right - 92, row.top + 6, row.right - 12, row.bottom - 6}; }
bool deletable(const SettingsPanel::State& s, int i) {
    return i >= 0 && i < static_cast<int>(s.profileDeletable.size()) && s.profileDeletable[i];
}
D2D1_RECT_F chipRect(int i) {
    const float left = kLabelLeft + (i % 3) * kChipPitchX, top = kChipTop + (i / 3) * kChipPitchY;
    return {left, top, left + kChipW, top + kChipH};
}

// The Updates tab's buttons, left to right, for the current state.
std::vector<std::pair<SettingsControl, D2D1_RECT_F>> updateButtons(const SettingsPanel::State& s) {
    std::vector<SettingsControl> controls;
    if (s.updateAvailable) {
        controls.push_back(s.updateCanInstall ? SettingsControl::UpdateInstall : SettingsControl::UpdateOpenPage);
        if (!s.updateSkipped) controls.push_back(SettingsControl::UpdateSkip);
    }
    controls.push_back(SettingsControl::UpdateCheck);
    std::vector<std::pair<SettingsControl, D2D1_RECT_F>> out;
    float x = kLabelLeft;
    for (const auto c : controls) {
        out.push_back({c, {x, kUpdateButtonsTop, x + kUpdateButtonW, kUpdateButtonsBottom}});
        x += kUpdateButtonW + kUpdateButtonGap;
    }
    return out;
}

// Quality tab: which profile buttons show.
bool showSaveRevert(const SettingsPanel::State& s) { return s.profilesAvailable && s.profileModified; }

D2D1_RECT_F itemRect(int column, int i) {
    const float top = kListTop + 70 + i * kItemH;
    return {kListLeft[column], top, kListLeft[column] + kListW, top + kItemH - 8};
}
}  // namespace

bool SettingsPanel::initialize(pvrSessionHandle session, ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!m_surface.initialize(session, device, context, kWidth, kHeight)) return false;
    m_tabFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_labelFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_valueFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_buttonFormat = m_surface.makeTextFormat(38, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_noteFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_noteRightFormat = m_surface.makeTextFormat(28, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    m_iconFormat = m_surface.makeIconFormat(40);
    m_closeIconFormat = m_surface.makeIconFormat(34);
    m_listFormat = m_surface.makeTextFormat(32, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_titleFormat = m_surface.makeTextFormat(34, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_headFormat = m_surface.makeTextFormat(40, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_paraFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    m_paraFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    m_choiceFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    m_fieldFormat = m_surface.makeTextFormat(44, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_sideFormat = m_surface.makeTextFormat(36, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    m_sideIconFormat = m_surface.makeIconFormat(36);
    m_smallIconFormat = m_surface.makeIconFormat(26);
    m_columnFormat = m_surface.makeTextFormat(30, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
    winrt::com_ptr<IDWriteInlineObject> ellipsis;
    m_surface.dwrite()->CreateEllipsisTrimmingSign(m_listFormat.get(), ellipsis.put());
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    m_listFormat->SetTrimming(&trimming, ellipsis.get());
    m_listFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    winrt::com_ptr<IDWriteInlineObject> ellipsis2;
    m_surface.dwrite()->CreateEllipsisTrimmingSign(m_headFormat.get(), ellipsis2.put());
    m_headFormat->SetTrimming(&trimming, ellipsis2.get());
    m_headFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
}

void SettingsPanel::shutdown() { m_surface.shutdown(); }

float SettingsPanel::sliderValueAt(float u, SettingsTab tab) const {
    return std::clamp((u * kWidth - contentLeft(tab) - kTrackLeft) / (kTrackRight - kTrackLeft), 0.0f, 1.0f);
}

float SettingsPanel::maxProfileScroll(size_t count) {
    return std::max(0.0f, count * kPlPitch - kPlBottom + kPlTop);
}

float SettingsPanel::maxTabScroll() {
    return std::max(0.0f, (kTabCount - 1) * kSidePitch + kSideItemH - (kSideBottom - kSideTop));
}

bool SettingsPanel::onSidebar(float u, SettingsTab tab) { return tab != SettingsTab::Game && u * kWidth < kSidebarWidth; }

bool SettingsPanel::isSlider(SettingsControl c) {
    return c == SettingsControl::SizeSlider || c == SettingsControl::DistanceSlider || c == SettingsControl::Brightness ||
           c == SettingsControl::HeadsetVolume || c == SettingsControl::LocalDimming || c == SettingsControl::RenderRate ||
           c == SettingsControl::GameRenderRate || c == SettingsControl::RecBitrate;
}

SettingsHit SettingsPanel::hitTest(float u, float v, const State& s) const {
    const float y = v * kHeight;
    if (onSidebar(u, s.tab)) {
        const float sx = u * kWidth;
        if (y < kSideTop || y > kSideBottom) return {};
        for (int i = 0; i < kTabCount; ++i) {
            if (inside(tabRect(i, s.tabScroll), sx, y)) return {kTabs[i].control};
        }
        return {};
    }
    const float x = u * kWidth - contentLeft(s.tab);  // in the page's own coordinates
    if (s.tab == SettingsTab::Game && inside(kGameBack, x, y)) return {SettingsControl::GameBack};
    if (inside(kCloseRect, x, y)) return {SettingsControl::Close};
    auto slider = [&](float row) {
        const D2D1_RECT_F r{kTrackLeft - 40, row - kRowH / 2, kTrackRight + 40, row + kRowH / 2};
        return inside(r, x, y);
    };
    auto choice = [&](float row, const Choice& c, SettingsControl control) -> SettingsHit {
        if (!c.enabled) return {};
        const int n = static_cast<int>(c.labels.size());
        for (int i = 0; i < n; ++i) {
            if (inside(choiceRect(row, i, n), x, y)) return {control, i};
        }
        return {};
    };
    switch (s.tab) {
        case SettingsTab::Display:
            if (slider(kRow[0])) return {SettingsControl::SizeSlider};
            if (slider(kRow[1])) return {SettingsControl::DistanceSlider};
            if (inside(kCurvedRect, x, y)) return {SettingsControl::Curved};
            if (inside(kFlatRect, x, y)) return {SettingsControl::Flat};
            if (inside(rowRect(kRow[3]), x, y)) return {SettingsControl::Environment};
            if (inside(kRecenterRect, x, y)) return {SettingsControl::Recenter};
            if (inside(kRoomSetupRect, x, y)) return {SettingsControl::RoomSetup};
            if (inside(kClockRect, x, y)) return {SettingsControl::Clock12};
            if (inside(kSceneryRect, x, y)) return {SettingsControl::BackgroundScenery};
            if (inside(kPictureRect, x, y)) return {SettingsControl::BackgroundPicture};
            if (!s.choosingPicture && inside(kChooseRect, x, y)) return {SettingsControl::BackgroundChoose};
            break;
        case SettingsTab::Headset:
            if (s.volumeValid) {
                if (inside(kMuteRect, x, y)) return {SettingsControl::HeadsetMute};
                if (slider(kHsVolume)) return {SettingsControl::HeadsetVolume};
            }
            if (!s.pimaxValid) break;
            if (slider(kHsBrightness)) return {SettingsControl::Brightness};
            if (s.dimmingSupported && !s.dimmingLocked && slider(kHsDimming)) return {SettingsControl::LocalDimming};
            break;
        case SettingsTab::Quality:
            if (!s.pimaxValid) break;
            if (s.qualityView == QualityView::Profiles) {
                if (s.confirmProfile >= 0 || s.deleteProfile >= 0) {
                    if (inside(kConfirmRect, x, y)) return {SettingsControl::ProfileConfirm};
                    if (inside(kConfirmCancel, x, y)) return {SettingsControl::ProfileCancel};
                } else {
                    if (inside(kListBack, x, y)) return {SettingsControl::ProfileBack};
                    if (!s.profileBusy && inside(kListNew, x, y)) return {SettingsControl::ProfileNew};
                }
                if (y < kPlTop || y > kPlBottom || s.profileBusy) break;
                for (int i = 0; i < static_cast<int>(s.profileTitles.size()); ++i) {
                    const D2D1_RECT_F row = profileRow(i, s.profileScroll);
                    if (deletable(s, i) && inside(trashRect(row), x, y)) return {SettingsControl::ProfileDelete, i};
                    if (inside(row, x, y)) return {SettingsControl::ProfileItem, i};
                }
                break;
            }
            if (s.qualityView == QualityView::NewProfile) {
                for (int i = 0; i < std::min<int>(kMaxChips, static_cast<int>(s.nameChips.size())); ++i) {
                    if (inside(chipRect(i), x, y)) return {SettingsControl::NameChip, i};
                }
                if (!s.profileBusy && inside(kCreateRect, x, y)) return {SettingsControl::NameCreate};
                if (inside(kCancelRect, x, y)) return {SettingsControl::NameCancel};
                break;
            }
            if (s.profilesAvailable && !s.profileBusy) {
                if (inside(kProfileButton, x, y)) return {SettingsControl::ProfileOpen};
                if (showSaveRevert(s) && inside(kSaveRect, x, y)) return {SettingsControl::ProfileSave};
                if (showSaveRevert(s) && inside(kRevertRect, x, y)) return {SettingsControl::ProfileRevert};
                if (inside(kNewRect, x, y)) return {SettingsControl::ProfileNew};
            }
            if (slider(kQRender)) return {SettingsControl::RenderRate};
            if (auto h = choice(kQQuad, s.quad, SettingsControl::QuadViews); h.control != SettingsControl::None) return h;
            if (auto h = choice(kQCenter, s.center, SettingsControl::CenterRendering); h.control != SettingsControl::None) return h;
            if (s.aswAvailable && inside(rowRect(kQSmoothing), x, y)) return {SettingsControl::SmartSmoothing};
            break;
        case SettingsTab::Game:
            if (!s.pimaxValid || !s.gameLoaded) break;
            if (auto h = choice(kGRender, s.gameRender, SettingsControl::GameRender); h.control != SettingsControl::None) return h;
            if (s.gameCustomRate && slider(kGRate)) return {SettingsControl::GameRenderRate};
            if (auto h = choice(kGQuad, s.gameQuad, SettingsControl::GameQuadViews); h.control != SettingsControl::None) return h;
            if (auto h = choice(kGCenter, s.gameCenter, SettingsControl::GameCenterRendering); h.control != SettingsControl::None) {
                return h;
            }
            if (s.gameAswAvailable && inside(rowRect(kGSmooth), x, y)) return {SettingsControl::GameSmoothing};
            if (inside(rowRect(kGHalf), x, y)) return {SettingsControl::GameHalfRate};
            if (inside(kResetRect, x, y)) return {SettingsControl::GameReset};
            if (inside(kPlayRect, x, y)) return {SettingsControl::GamePlay};
            break;
        case SettingsTab::Audio:
            for (int i = 0; i < std::min<int>(kMaxItems, static_cast<int>(s.outputs.size())); ++i) {
                if (inside(itemRect(0, i), x, y)) return {SettingsControl::AudioOutput, i};
            }
            for (int i = 0; i < std::min<int>(kMaxItems, static_cast<int>(s.inputs.size())); ++i) {
                if (inside(itemRect(1, i), x, y)) return {SettingsControl::AudioInput, i};
            }
            if (s.canRestore && inside(kRestoreRect, x, y)) return {SettingsControl::AudioRestore};
            break;
        case SettingsTab::Updates:
            if (!s.updateBusy) {
                for (const auto& [control, r] : updateButtons(s)) {
                    if (inside(r, x, y)) return {control};
                }
            }
            if (inside(rowRect(kUpdateAutoRow), x, y)) return {SettingsControl::UpdateAuto};
            break;
        case SettingsTab::Overlay:
            if (s.handsFreeSupported && inside(rowRect(kOvHandsFree), x, y)) return {SettingsControl::HandsFree};
            if (inside(rowRect(kOvScreens), x, y)) return {SettingsControl::ScreensToView};
            if (s.autoRepairEnabled && inside(rowRect(kOvRepair), x, y)) return {SettingsControl::AutoRepair};
            break;
        case SettingsTab::Recording: {
            const std::pair<const Choice*, SettingsControl> choices[] = {
                {&s.recResolution, SettingsControl::RecResolution}, {&s.recAspect, SettingsControl::RecAspect},
                {&s.recEye, SettingsControl::RecEye}, {&s.recFps, SettingsControl::RecFps}};
            for (int i = 0; i < 4; ++i) {
                if (auto h = choice(kRecRow[i], *choices[i].first, choices[i].second); h.control != SettingsControl::None) return h;
            }
            const D2D1_RECT_F bitrate{kTrackLeft - 40, kRecRow[4] - kRecPitch / 2, kTrackRight + 40, kRecRow[4] + kRecPitch / 2};
            if (inside(bitrate, x, y)) return {SettingsControl::RecBitrate};
            if (inside(recToggleRow(kRecRow[5]), x, y)) return {SettingsControl::RecMic};
            if (inside(recToggleRow(kRecRow[6]), x, y)) return {SettingsControl::RecWatermark};
            if (auto h = choice(kRecRow[7], s.shotEye, SettingsControl::ShotEye); h.control != SettingsControl::None) return h;
            if (auto h = choice(kRecRow[8], s.shotFormat, SettingsControl::ShotFormat); h.control != SettingsControl::None) return h;
            break;
        }
        case SettingsTab::Shortcuts:
            for (int row = 0; row < static_cast<int>(s.shortcuts.size()); ++row) {
                for (int column = 0; column < 2; ++column) {
                    const D2D1_RECT_F field = shortcutField(row, column);
                    const bool capturing = s.captureRow == row && s.captureColumn == column;
                    if (!capturing && !s.shortcuts[row].keys[column].empty() && inside(shortcutClear(field), x, y)) {
                        return {SettingsControl::ShortcutClear, row * 2 + column};
                    }
                    if (inside(field, x, y)) return {SettingsControl::ShortcutField, row * 2 + column};
                }
            }
            break;
        case SettingsTab::Tips: break;
    }
    return {};
}

void SettingsPanel::drawSidebar(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    // A lighter strip: the sheet's own rounded shape, cut off at the sidebar's edge.
    d2d->PushAxisAlignedClip({0, 0, static_cast<float>(kSidebarWidth), static_cast<float>(kHeight)}, D2D1_ANTIALIAS_MODE_ALIASED);
    brush->SetColor({1, 1, 1, 0.035f});
    d2d->FillRoundedRectangle({{3, 3, static_cast<float>(kWidth) - 3, static_cast<float>(kHeight) - 3}, 37, 37}, brush);
    d2d->PopAxisAlignedClip();
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({kSidebarWidth - 1.5f, 40, kSidebarWidth + 1.5f, kHeight - 40.0f}, brush);

    d2d->PushAxisAlignedClip({0, kSideTop, static_cast<float>(kSidebarWidth), kSideBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < kTabCount; ++i) {
        const D2D1_RECT_F r = tabRect(i, s.tabScroll);
        if (r.bottom < kSideTop || r.top > kSideBottom) continue;
        const bool active = s.tab == kTabs[i].tab;
        const bool hover = s.hover.control == kTabs[i].control;
        const bool pressed = s.pressed.control == kTabs[i].control;
        if (active || hover || pressed) {
            D2D1_COLOR_F fill = active ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, hover ? 0.36f : 0.28f} : D2D1_COLOR_F{1, 1, 1, 0.10f};
            if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.5f};
            brush->SetColor(fill);
            d2d->FillRoundedRectangle({r, 22, 22}, brush);
        }
        brush->SetColor(active ? kText : kTextDim);
        d2d->DrawText(kTabs[i].icon, 1, m_sideIconFormat.get(), {r.left + 14, r.top, r.left + 74, r.bottom}, brush);
        d2d->DrawText(kTabs[i].label, static_cast<UINT32>(wcslen(kTabs[i].label)), m_sideFormat.get(),
                      {r.left + 88, r.top, r.right - 10, r.bottom}, brush);
    }
    d2d->PopAxisAlignedClip();

    const float maxS = maxTabScroll();
    if (maxS > 0) {
        const float trackTop = kSideTop + 6, trackBottom = kSideBottom - 6;
        const float viewFraction = (kSideBottom - kSideTop) / (kSideBottom - kSideTop + maxS);
        const float thumb = std::max(60.0f, (trackBottom - trackTop) * viewFraction);
        const float y = trackTop + (trackBottom - trackTop - thumb) * (std::clamp(s.tabScroll, 0.0f, maxS) / maxS);
        brush->SetColor(D2D1_COLOR_F{1, 1, 1, 0.25f});
        d2d->FillRoundedRectangle({{kSidebarWidth - 12.0f, y, kSidebarWidth - 6.0f, y + thumb}, 3, 3}, brush);
    }
}

void SettingsPanel::drawSlider(float y, SettingsControl control, const wchar_t* label, float value,
                               const std::wstring& text, const State& s, bool enabled) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    brush->SetColor(enabled ? kText : kTextDim);
    d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_labelFormat.get(), {kLabelLeft, y - 40, kTrackLeft - 20, y + 40},
                  brush);
    const float knobX = kTrackLeft + std::clamp(value, 0.0f, 1.0f) * (kTrackRight - kTrackLeft);
    brush->SetColor({1, 1, 1, 0.16f});
    d2d->FillRoundedRectangle({{kTrackLeft, y - 6, kTrackRight, y + 6}, 6, 6}, brush);
    brush->SetColor(enabled ? kAccent : kTextOff);
    d2d->FillRoundedRectangle({{kTrackLeft, y - 6, knobX, y + 6}, 6, 6}, brush);
    const bool active = enabled && (s.hover.control == control || s.pressed.control == control);
    brush->SetColor(enabled ? D2D1_COLOR_F{1, 1, 1, 1} : D2D1_COLOR_F{0.6f, 0.62f, 0.66f, 1});
    d2d->FillEllipse({{knobX, y}, active ? 26.0f : 21.0f, active ? 26.0f : 21.0f}, brush);
    brush->SetColor(enabled ? kText : kTextDim);
    d2d->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_valueFormat.get(),
                  {kTrackRight + 20, y - 40, kValueRight, y + 40}, brush);
}

void SettingsPanel::drawToggle(float y, SettingsControl control, const wchar_t* label, bool on, const State& s,
                               const wchar_t* note, bool enabled) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const bool hover = enabled && s.hover.control == control;
    if (hover) {
        brush->SetColor({1, 1, 1, 0.06f});
        d2d->FillRoundedRectangle({rowRect(y), 22, 22}, brush);
    }
    brush->SetColor(enabled ? kText : kTextDim);
    d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_labelFormat.get(),
                  {kLabelLeft, y - 40, kTrackLeft - 20, y + 40}, brush);
    // Switch: pill with a knob.
    const D2D1_RECT_F r = toggleRect(y);
    brush->SetColor(!enabled ? D2D1_COLOR_F{1, 1, 1, 0.08f} : on ? kAccent : D2D1_COLOR_F{1, 1, 1, 0.20f});
    d2d->FillRoundedRectangle({r, kToggleH / 2, kToggleH / 2}, brush);
    brush->SetColor(enabled ? D2D1_COLOR_F{1, 1, 1, 1} : D2D1_COLOR_F{0.6f, 0.62f, 0.66f, 1});
    const float kx = on ? r.right - kToggleH / 2 : r.left + kToggleH / 2;
    d2d->FillEllipse({{kx, y}, kToggleH / 2 - 7, kToggleH / 2 - 7}, brush);
    if (note) {
        brush->SetColor(kTextDim);
        d2d->DrawText(note, static_cast<UINT32>(wcslen(note)), m_noteFormat.get(), {r.right + 40, y - 40, kValueRight, y + 40},
                      brush);
    }
}

void SettingsPanel::drawButton(const D2D1_RECT_F& r, SettingsControl control, const wchar_t* icon,
                               const wchar_t* label, bool on, const State& s, int index, bool enabled) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const bool hover = enabled && s.hover.control == control && s.hover.index == index;
    const bool pressed = enabled && s.pressed.control == control && s.pressed.index == index;
    D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.08f};
    if (on) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.38f : 0.28f};
    if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.55f};
    if (!enabled) fill = {1, 1, 1, 0.04f};
    brush->SetColor(fill);
    d2d->FillRoundedRectangle({r, 22, 22}, brush);
    brush->SetColor(enabled ? kText : kTextOff);
    if (icon) {
        // Icon left of the label, centered together.
        winrt::com_ptr<IDWriteTextLayout> layout;
        m_surface.dwrite()->CreateTextLayout(label, static_cast<UINT32>(wcslen(label)), m_buttonFormat.get(), 2000, 100,
                                             layout.put());
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        const float iconW = 44, gap = 16, total = iconW + gap + m.width;
        const float left = (r.left + r.right - total) / 2;
        d2d->DrawText(icon, static_cast<UINT32>(wcslen(icon)), m_iconFormat.get(), {left, r.top, left + iconW, r.bottom}, brush);
        d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_buttonFormat.get(),
                      {left + iconW + gap - 1000 + m.width / 2, r.top, left + iconW + gap + 1000 + m.width / 2, r.bottom},
                      brush);
    } else {
        d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_buttonFormat.get(), r, brush);
    }
}

void SettingsPanel::drawChoice(float y, SettingsControl control, const wchar_t* label, const Choice& c, const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    brush->SetColor(c.enabled ? kText : kTextDim);
    d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_labelFormat.get(), {kLabelLeft, y - 40, kTrackLeft - 20, y + 40},
                  brush);
    const int n = static_cast<int>(c.labels.size());
    for (int i = 0; i < n; ++i) {
        const D2D1_RECT_F r = choiceRect(y, i, n);
        const bool on = i == c.selected;
        const bool hover = c.enabled && s.hover.control == control && s.hover.index == i;
        const bool pressed = c.enabled && s.pressed.control == control && s.pressed.index == i;
        D2D1_COLOR_F fill{1, 1, 1, hover ? 0.14f : 0.06f};
        if (on) fill = {kAccent.r, kAccent.g, kAccent.b, c.enabled ? (hover ? 0.55f : 0.42f) : 0.18f};
        if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.65f};
        brush->SetColor(fill);
        d2d->FillRoundedRectangle({r, 18, 18}, brush);
        brush->SetColor(!c.enabled ? kTextOff : on ? kText : kTextDim);
        const auto& text = c.labels[i];
        d2d->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_choiceFormat.get(), r, brush);
    }
}

void SettingsPanel::drawNote(const D2D1_RECT_F& r, const std::wstring& text, const D2D1_COLOR_F& color) {
    if (text.empty()) return;
    auto* brush = m_surface.brush();
    brush->SetColor(color);
    m_surface.d2d()->DrawText(text.c_str(), static_cast<UINT32>(text.size()), m_paraFormat.get(), r, brush);
}

void SettingsPanel::drawDeviceList(float x, const wchar_t* title, const std::vector<std::wstring>& names,
                                   int selected, SettingsControl control, const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const int column = control == SettingsControl::AudioOutput ? 0 : 1;
    brush->SetColor(kText);
    d2d->DrawText(title, static_cast<UINT32>(wcslen(title)), m_titleFormat.get(), {x + 10, kListTop, x + kListW, kListTop + 60},
                  brush);
    const int count = std::min<int>(kMaxItems, static_cast<int>(names.size()));
    for (int i = 0; i < count; ++i) {
        const D2D1_RECT_F r = itemRect(column, i);
        const bool isDefault = i == selected;
        const bool hover = s.hover.control == control && s.hover.index == i;
        const bool pressed = s.pressed.control == control && s.pressed.index == i;
        if (isDefault || hover || pressed) {
            D2D1_COLOR_F fill = isDefault ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.26f} : D2D1_COLOR_F{1, 1, 1, 0.08f};
            if (hover && isDefault) fill.a = 0.34f;
            if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.5f};
            brush->SetColor(fill);
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
        }
        if (isDefault) {
            brush->SetColor(D2D1_COLOR_F{0.75f, 0.86f, 1.0f, 1});
            d2d->DrawText(L"", 1, m_iconFormat.get(), {r.left + 8, r.top, r.left + 68, r.bottom}, brush);  // CheckMark
        }
        brush->SetColor(isDefault ? kText : kTextDim);
        d2d->DrawText(names[i].c_str(), static_cast<UINT32>(names[i].size()), m_listFormat.get(),
                      {r.left + 76, r.top, r.right - 16, r.bottom}, brush);
    }
    if (static_cast<int>(names.size()) > kMaxItems) {
        wchar_t more[32];
        swprintf(more, 32, L"+%d more", static_cast<int>(names.size()) - kMaxItems);
        brush->SetColor(kTextDim);
        const D2D1_RECT_F last = itemRect(column, kMaxItems);
        d2d->DrawText(more, static_cast<UINT32>(wcslen(more)), m_noteFormat.get(), {last.left + 76, last.top, last.right, last.top + 40},
                      brush);
    }
}

void SettingsPanel::draw(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    m_surface.beginDraw();

    brush->SetColor(kBackground);
    d2d->FillRoundedRectangle({{0, 0, kWidth, kHeight}, 40, 40}, brush);
    brush->SetColor(kBorder);
    d2d->DrawRoundedRectangle({{1.5f, 1.5f, kWidth - 1.5f, kHeight - 1.5f}, 39, 39}, brush, 3);

    if (s.tab != SettingsTab::Game) drawSidebar(s);
    // The page, in its own coordinates.
    d2d->SetTransform(D2D1::Matrix3x2F::Translation(contentLeft(s.tab), 0));
    if (s.tab == SettingsTab::Game) {
        drawButton(kGameBack, SettingsControl::GameBack, L"", L"Games", false, s);  // Back
        brush->SetColor(kText);
        d2d->DrawText(s.gameName.c_str(), static_cast<UINT32>(s.gameName.size()), m_headFormat.get(), kGameTitle, brush);
    } else {
        for (const auto& tab : kTabs) {
            if (tab.tab != s.tab) continue;
            brush->SetColor(kText);
            d2d->DrawText(tab.label, static_cast<UINT32>(wcslen(tab.label)), m_headFormat.get(), kPageTitle, brush);
        }
    }
    {
        // Close: an X in the corner.
        const bool hover = s.hover.control == SettingsControl::Close;
        const bool pressed = s.pressed.control == SettingsControl::Close;
        brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.55f} : D2D1_COLOR_F{1, 1, 1, hover ? 0.16f : 0.08f});
        d2d->FillRoundedRectangle({kCloseRect, 24, 24}, brush);
        brush->SetColor(hover ? kText : kTextDim);
        d2d->DrawText(L"\uE711", 1, m_closeIconFormat.get(), kCloseRect, brush);  // Cancel (X)
    }
    brush->SetColor({1, 1, 1, 0.08f});
    d2d->FillRectangle({40, 128, kContentW - 40.0f, 131}, brush);

    switch (s.tab) {
        case SettingsTab::Display: {
            drawSlider(kRow[0], SettingsControl::SizeSlider, s.theater ? L"Size (theater)" : L"Size", s.size, s.sizeText, s);
            drawSlider(kRow[1], SettingsControl::DistanceSlider, s.theater ? L"Distance (theater)" : L"Distance", s.distance,
                       s.distanceText, s);
            brush->SetColor(kText);
            d2d->DrawText(L"Layout", 6, m_labelFormat.get(), {kLabelLeft, kRow[2] - 40, kTrackLeft - 20, kRow[2] + 40}, brush);
            drawButton(kCurvedRect, SettingsControl::Curved, nullptr, L"Curved", s.curved, s);
            drawButton(kFlatRect, SettingsControl::Flat, nullptr, L"Flat", !s.curved, s);
            drawToggle(kRow[3], SettingsControl::Environment, L"Environment", s.environment, s, L"Shown when no game runs");
            brush->SetColor(s.environment ? kText : kTextDim);
            d2d->DrawText(L"Background", 10, m_labelFormat.get(), {kLabelLeft, 615, kTrackLeft - 20, 695}, brush);
            drawButton(kSceneryRect, SettingsControl::BackgroundScenery, nullptr, L"Clouds", s.environment && !s.pictureOn, s);
            drawButton(kPictureRect, SettingsControl::BackgroundPicture, nullptr, L"My picture", s.environment && s.pictureOn, s);
            drawButton(kChooseRect, SettingsControl::BackgroundChoose, nullptr,
                       s.choosingPicture ? L"Reading the picture…" : L"Choose a picture…", false, s, -1, !s.choosingPicture);
            drawNote(kPictureNoteRect, s.pictureNote, s.pictureError ? kError : kTextDim);
            drawButton(kClockRect, SettingsControl::Clock12, L"\uE823", s.clock12 ? L"12-hour clock" : L"24-hour clock", false, s);
            drawButton(kRecenterRect, SettingsControl::Recenter, L"", L"Recenter", false, s);       // Location
            drawButton(kRoomSetupRect, SettingsControl::RoomSetup, L"", L"Room setup", false, s);   // Home
            break;
        }
        case SettingsTab::Headset: drawHeadset(s); break;
        case SettingsTab::Quality:
            if (!s.pimaxValid) {
                drawNote({kLabelLeft, 200, kValueRight, 320},
                         s.pimaxLoaded ? L"Pimax service not available. Is Pimax EVO or Pimax Play running?" : L"Reading Pimax settings…",
                         kTextDim);
            } else if (s.qualityView == QualityView::Profiles) {
                drawProfiles(s);
            } else if (s.qualityView == QualityView::NewProfile) {
                drawNewProfile(s);
            } else {
                drawQuality(s);
            }
            break;
        case SettingsTab::Game: drawGame(s); break;
        case SettingsTab::Audio: {
            drawDeviceList(kListLeft[0], L"Output", s.outputs, s.defaultOutput, SettingsControl::AudioOutput, s);
            drawDeviceList(kListLeft[1], L"Input", s.inputs, s.defaultInput, SettingsControl::AudioInput, s);
            if (s.canRestore) {
                drawButton(kRestoreRect, SettingsControl::AudioRestore, L"", L"Restore previous", false, s);  // Undo
                brush->SetColor(kTextDim);
                d2d->DrawText(s.restoreText.c_str(), static_cast<UINT32>(s.restoreText.size()), m_noteFormat.get(),
                              {kRestoreRect.right + 30, kRestoreRect.top, kValueRight, kRestoreRect.bottom}, brush);
            } else {
                brush->SetColor(kTextDim);
                const wchar_t* hint = L"Sets the Windows default and communications device.";
                d2d->DrawText(hint, static_cast<UINT32>(wcslen(hint)), m_noteFormat.get(),
                              {kRestoreRect.left, kRestoreRect.top, kValueRight, kRestoreRect.bottom}, brush);
            }
            break;
        }
        case SettingsTab::Overlay: drawOverlayTab(s); break;
        case SettingsTab::Recording: drawRecording(s); break;
        case SettingsTab::Shortcuts: drawShortcuts(s); break;
        case SettingsTab::Updates: drawUpdates(s); break;
        case SettingsTab::Tips: drawTips(s); break;
    }
    d2d->SetTransform(D2D1::Matrix3x2F::Identity());
}

void SettingsPanel::drawHeadset(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    if (s.volumeValid) {
        drawSlider(kHsVolume, SettingsControl::HeadsetVolume, L"Volume", s.muted ? 0.0f : s.volume,
                   s.muted ? std::wstring(L"Muted") : s.volumeText, s);
        // Speaker / muted speaker button between the label and the track.
        const bool hover = s.hover.control == SettingsControl::HeadsetMute;
        const bool pressed = s.pressed.control == SettingsControl::HeadsetMute;
        D2D1_COLOR_F fill{1, 1, 1, hover ? 0.16f : 0.08f};
        if (s.muted) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.38f : 0.28f};
        if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.55f};
        brush->SetColor(fill);
        d2d->FillRoundedRectangle({kMuteRect, 20, 20}, brush);
        brush->SetColor(kText);
        d2d->DrawText(s.muted ? L"" : L"", 1, m_iconFormat.get(), kMuteRect, brush);  // Mute / Volume
        brush->SetColor(kTextDim);
        d2d->DrawText(s.volumeNote.c_str(), static_cast<UINT32>(s.volumeNote.size()), m_noteFormat.get(),
                      {kTrackLeft, kHsVolume + 34, kValueRight, kHsVolume + 74}, brush);
    }
    if (!s.pimaxValid) {
        drawNote({kLabelLeft, kHsBrightness - 40, kValueRight, kHsBrightness + 80},
                 s.pimaxLoaded ? L"Pimax service not available. Is Pimax EVO or Pimax Play running?" : L"Reading Pimax settings…",
                 kTextDim);
        return;
    }
    drawSlider(kHsBrightness, SettingsControl::Brightness, L"Brightness", s.brightness, s.brightnessText, s);
    if (s.dimmingSupported) {
        drawSlider(kHsDimming, SettingsControl::LocalDimming, L"Local dimming", s.dimming, s.dimmingText, s, !s.dimmingLocked);
        if (!s.dimmingNote.empty()) {
            brush->SetColor(s.dimmingLocked ? kWarn : kTextDim);
            d2d->DrawText(s.dimmingNote.c_str(), static_cast<UINT32>(s.dimmingNote.size()), m_noteFormat.get(),
                          {kTrackLeft, kHsDimming + 34, kValueRight, kHsDimming + 74}, brush);
        }
    }
    drawNote(kHeadsetNoteRect, s.headsetNote, kTextDim);
}

void SettingsPanel::drawQuality(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    brush->SetColor(kText);
    d2d->DrawText(L"Profile", 7, m_labelFormat.get(), {kLabelLeft, kProfileRow - 40, kTrackLeft - 20, kProfileRow + 40}, brush);
    if (!s.profilesAvailable) {
        drawNote({kTrackLeft, kProfileRow - 30, kValueRight, kProfileRow + 90},
                 L"Profiles need Pimax EVO. With Pimax Play these are Pimax's global settings; each game can still have "
                 L"its own (the gear on its tile in Games).",
                 kTextDim);
    } else {
        // Profile button: title and a chevron; opens the list.
        const bool enabled = !s.profileBusy;
        const bool hover = enabled && s.hover.control == SettingsControl::ProfileOpen;
        const bool pressed = enabled && s.pressed.control == SettingsControl::ProfileOpen;
        brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.55f}
                                : D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, hover ? 0.36f : 0.22f});
        d2d->FillRoundedRectangle({kProfileButton, 22, 22}, brush);
        brush->SetColor(kText);
        const D2D1_RECT_F r = kProfileButton;
        d2d->DrawText(s.profileTitle.c_str(), static_cast<UINT32>(s.profileTitle.size()), m_listFormat.get(),
                      {r.left + 28, r.top, r.right - 70, r.bottom}, brush);
        d2d->DrawText(L"", 1, m_iconFormat.get(), {r.right - 70, r.top, r.right - 14, r.bottom}, brush);  // ChevronDown
        if (showSaveRevert(s)) {
            drawButton(kSaveRect, SettingsControl::ProfileSave, nullptr, s.profileIsDefault ? L"Save as" : L"Save", true, s, -1,
                       enabled);
            drawButton(kRevertRect, SettingsControl::ProfileRevert, nullptr, L"Revert", false, s, -1, enabled);
        }
        drawButton(kNewRect, SettingsControl::ProfileNew, L"", L"New", false, s, -1, enabled);  // Add

        std::wstring status;
        D2D1_COLOR_F color = kTextDim;
        if (s.profileBusy) {
            status = L"Working…";
        } else if (!s.profileMessage.empty()) {
            status = s.profileMessage;
            color = s.profileMessageError ? kError : kHighlight;
        } else if (s.profileModified) {
            status = s.profileIsDefault ? L"Changed. Pimax EVO's Default profile can't be overwritten: Save as makes a new one."
                                        : L"Changed since saved. Save keeps it in this profile; Revert goes back.";
            color = kWarn;
        } else {
            status = L"Saved in the Pimax EVO profile";
        }
        brush->SetColor(color);
        d2d->DrawText(status.c_str(), static_cast<UINT32>(status.size()), m_noteFormat.get(), kStatusRect, brush);
    }

    drawSlider(kQRender, SettingsControl::RenderRate, L"Render quality", s.renderRate, s.renderText, s);
    drawChoice(kQQuad, SettingsControl::QuadViews, L"Quad Views", s.quad, s);
    if (!s.quadNote.empty()) {
        brush->SetColor(s.quad.enabled ? kTextDim : kWarn);
        d2d->DrawText(s.quadNote.c_str(), static_cast<UINT32>(s.quadNote.size()), m_noteFormat.get(),
                      {kTrackLeft, kQQuad + 42, kValueRight, kQQuad + 80}, brush);
    }
    drawChoice(kQCenter, SettingsControl::CenterRendering, L"Center rendering", s.center, s);
    if (!s.centerNote.empty()) {
        brush->SetColor(kTextDim);
        d2d->DrawText(s.centerNote.c_str(), static_cast<UINT32>(s.centerNote.size()), m_noteFormat.get(),
                      {kTrackLeft, kQCenter + 42, kValueRight, kQCenter + 80}, brush);
    }
    drawToggle(kQSmoothing, SettingsControl::SmartSmoothing, L"Smart Smoothing", s.smartSmoothing, s,
               s.aswAvailable ? L"Fills in frames when the game can't keep up" : L"Not available", s.aswAvailable);
    drawNote(kQualityNoteRect, s.qualityNote, kTextDim);
}

void SettingsPanel::drawProfiles(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    if (s.deleteProfile >= 0 && s.deleteProfile < static_cast<int>(s.profileTitles.size())) {
        const std::wstring text = L"Delete " + s.profileTitles[s.deleteProfile] + L"? This can't be undone.";
        drawNote(kConfirmText, text, kWarn);
        drawButton(kConfirmRect, SettingsControl::ProfileConfirm, L"\uE74D", L"Delete", true, s);  // Delete
        drawButton(kConfirmCancel, SettingsControl::ProfileCancel, nullptr, L"Cancel", false, s);
    } else if (s.confirmProfile >= 0 && s.confirmProfile < static_cast<int>(s.profileTitles.size())) {
        const std::wstring text = L"Switch to " + s.profileTitles[s.confirmProfile] + L"? The unsaved changes in " +
                                  s.profileTitle + L" are lost.";
        drawNote(kConfirmText, text, kWarn);
        drawButton(kConfirmRect, SettingsControl::ProfileConfirm, nullptr, L"Switch", true, s);
        drawButton(kConfirmCancel, SettingsControl::ProfileCancel, nullptr, L"Cancel", false, s);
    } else {
        drawButton(kListBack, SettingsControl::ProfileBack, L"", L"Back", false, s);  // Back
        brush->SetColor(kText);
        d2d->DrawText(L"Pimax EVO profiles", 18, m_headFormat.get(), kListTitle, brush);
        drawButton(kListNew, SettingsControl::ProfileNew, L"", L"New profile", false, s, -1, !s.profileBusy);  // Add
    }

    d2d->PushAxisAlignedClip({0, kPlTop - 4, kContentW, kPlBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < static_cast<int>(s.profileTitles.size()); ++i) {
        const D2D1_RECT_F r = profileRow(i, s.profileScroll);
        if (r.bottom < kPlTop || r.top > kPlBottom) continue;
        const bool current = i == s.currentProfile;
        const bool pending = i == s.confirmProfile || i == s.deleteProfile;
        const bool hover = s.hover.control == SettingsControl::ProfileItem && s.hover.index == i;
        const bool pressed = s.pressed.control == SettingsControl::ProfileItem && s.pressed.index == i;
        D2D1_COLOR_F fill{1, 1, 1, hover ? 0.12f : 0.05f};
        if (current) fill = {kAccent.r, kAccent.g, kAccent.b, hover ? 0.34f : 0.26f};
        if (pressed || pending) fill = {kAccent.r, kAccent.g, kAccent.b, 0.5f};
        brush->SetColor(fill);
        d2d->FillRoundedRectangle({r, 18, 18}, brush);
        if (current) {
            brush->SetColor(D2D1_COLOR_F{0.75f, 0.86f, 1.0f, 1});
            d2d->DrawText(L"", 1, m_iconFormat.get(), {r.left + 8, r.top, r.left + 68, r.bottom}, brush);  // CheckMark
        }
        brush->SetColor(current ? kText : kTextDim);
        const auto& title = s.profileTitles[i];
        d2d->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_listFormat.get(),
                      {r.left + 76, r.top, r.right - 260, r.bottom}, brush);
        if (current) {
            const wchar_t* tag = s.profileModified ? L"Active, changed" : L"Active";
            brush->SetColor(s.profileModified ? kWarn : kTextDim);
            d2d->DrawText(tag, static_cast<UINT32>(wcslen(tag)), m_noteFormat.get(), {r.right - 250, r.top + 20, r.right - 16, r.bottom},
                          brush);
        }
        if (deletable(s, i)) {
            const D2D1_RECT_F t = trashRect(r);
            const bool th = s.hover.control == SettingsControl::ProfileDelete && s.hover.index == i;
            const bool tp = s.pressed.control == SettingsControl::ProfileDelete && s.pressed.index == i;
            if (th || tp) {
                brush->SetColor(tp ? D2D1_COLOR_F{kError.r, kError.g, kError.b, 0.45f} : D2D1_COLOR_F{1, 1, 1, 0.12f});
                d2d->FillRoundedRectangle({t, 14, 14}, brush);
            }
            brush->SetColor(th || tp ? kError : kTextDim);
            d2d->DrawText(L"\uE74D", 1, m_iconFormat.get(), t, brush);  // Delete
        }
    }
    d2d->PopAxisAlignedClip();

    const float maxS = maxProfileScroll(s.profileTitles.size());
    if (maxS > 0) {
        const float trackTop = kPlTop + 6, trackBottom = kPlBottom - 6;
        const float viewFraction = (kPlBottom - kPlTop) / (kPlBottom - kPlTop + maxS);
        const float thumb = std::max(60.0f, (trackBottom - trackTop) * viewFraction);
        const float y = trackTop + (trackBottom - trackTop - thumb) * (s.profileScroll / maxS);
        brush->SetColor(D2D1_COLOR_F{1, 1, 1, 0.25f});
        d2d->FillRoundedRectangle({{kContentW - 30.0f, y, kContentW - 20.0f, y + thumb}, 5, 5}, brush);
    }
}

void SettingsPanel::drawNewProfile(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    brush->SetColor(kText);
    d2d->DrawText(L"New profile", 11, m_headFormat.get(), kNewTitle, brush);

    // Text field with a caret.
    brush->SetColor({1, 1, 1, 0.07f});
    d2d->FillRoundedRectangle({kFieldRect, 20, 20}, brush);
    brush->SetColor(s.newNameError ? kError : kAccent);
    d2d->DrawRoundedRectangle({kFieldRect, 20, 20}, brush, 3);
    const D2D1_RECT_F text{kFieldRect.left + 30, kFieldRect.top, kFieldRect.right - 30, kFieldRect.bottom};
    float caretX = text.left;
    if (s.newName.empty()) {
        brush->SetColor(kTextOff);
        d2d->DrawText(L"Profile name", 12, m_fieldFormat.get(), text, brush);
    } else {
        winrt::com_ptr<IDWriteTextLayout> layout;
        m_surface.dwrite()->CreateTextLayout(s.newName.c_str(), static_cast<UINT32>(s.newName.size()), m_fieldFormat.get(),
                                             10000, text.bottom - text.top, layout.put());
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        // Long names scroll left so the end stays visible.
        const float width = m.widthIncludingTrailingWhitespace;
        const float shift = std::max(0.0f, width - (text.right - text.left - 10));
        d2d->PushAxisAlignedClip(text, D2D1_ANTIALIAS_MODE_ALIASED);
        brush->SetColor(kText);
        d2d->DrawTextLayout({text.left - shift, text.top}, layout.get(), brush);
        d2d->PopAxisAlignedClip();
        caretX = text.left - shift + width;
    }
    if (s.caret) {
        brush->SetColor(kHighlight);
        d2d->FillRectangle({caretX + 2, kFieldRect.top + 24, caretX + 5, kFieldRect.bottom - 24}, brush);
    }
    brush->SetColor(s.newNameError ? kError : kTextDim);
    d2d->DrawText(s.newNameNote.c_str(), static_cast<UINT32>(s.newNameNote.size()), m_noteFormat.get(), kFieldNote, brush);

    const int chips = std::min<int>(kMaxChips, static_cast<int>(s.nameChips.size()));
    if (chips > 0) {
        brush->SetColor(kTextDim);
        const wchar_t* label = L"Or name it after a game:";
        d2d->DrawText(label, static_cast<UINT32>(wcslen(label)), m_noteFormat.get(), kChipsLabel, brush);
        for (int i = 0; i < chips; ++i) {
            const D2D1_RECT_F r = chipRect(i);
            const bool hover = s.hover.control == SettingsControl::NameChip && s.hover.index == i;
            const bool pressed = s.pressed.control == SettingsControl::NameChip && s.pressed.index == i;
            brush->SetColor(pressed ? D2D1_COLOR_F{kAccent.r, kAccent.g, kAccent.b, 0.55f} : D2D1_COLOR_F{1, 1, 1, hover ? 0.16f : 0.07f});
            d2d->FillRoundedRectangle({r, 18, 18}, brush);
            brush->SetColor(hover ? kText : kTextDim);
            d2d->DrawText(s.nameChips[i].c_str(), static_cast<UINT32>(s.nameChips[i].size()), m_listFormat.get(),
                          {r.left + 24, r.top, r.right - 20, r.bottom}, brush);
        }
    }

    drawButton(kCreateRect, SettingsControl::NameCreate, L"", L"Create", true, s, -1, !s.profileBusy);  // CheckMark
    drawButton(kCancelRect, SettingsControl::NameCancel, nullptr, L"Cancel", false, s);
    drawNote(kCreateNote, L"Starts from the current settings and becomes the active profile in Pimax EVO.", kTextDim);
}

void SettingsPanel::drawGame(const State& s) {
    if (!s.pimaxValid || !s.gameLoaded) {
        drawNote({kLabelLeft, 200, kValueRight, 320},
                 s.pimaxLoaded && !s.pimaxValid ? L"Pimax service not available. Is Pimax EVO or Pimax Play running?"
                                                : L"Reading the game's settings…",
                 kTextDim);
        return;
    }
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    drawChoice(kGRender, SettingsControl::GameRender, L"Render quality", s.gameRender, s);
    if (s.gameCustomRate) {
        drawSlider(kGRate, SettingsControl::GameRenderRate, L"Render scale", s.gameRenderRate, s.gameRenderText, s);
    } else {
        brush->SetColor(kTextDim);
        d2d->DrawText(s.gameRenderText.c_str(), static_cast<UINT32>(s.gameRenderText.size()), m_noteFormat.get(),
                      {kTrackLeft, kGRender + 42, kValueRight, kGRender + 80}, brush);
    }
    drawChoice(kGQuad, SettingsControl::GameQuadViews, L"Quad Views", s.gameQuad, s);
    drawChoice(kGCenter, SettingsControl::GameCenterRendering, L"Center rendering", s.gameCenter, s);
    brush->SetColor(kTextDim);
    const wchar_t* exclusive = L"For a game, Quad Views and Center rendering exclude each other, as in Pimax EVO.";
    d2d->DrawText(exclusive, static_cast<UINT32>(wcslen(exclusive)), m_noteFormat.get(), {kTrackLeft, kGCenter + 42, kValueRight, kGCenter + 80},
                  brush);
    drawToggle(kGSmooth, SettingsControl::GameSmoothing, L"Smart Smoothing", s.gameSmoothing, s,
               s.gameAswAvailable ? nullptr : L"Not available", s.gameAswAvailable);
    drawToggle(kGHalf, SettingsControl::GameHalfRate, L"Half frame rate", s.gameHalfRate, s,
               L"The game renders at half the headset's refresh rate");
    drawButton(kResetRect, SettingsControl::GameReset, L"", L"Reset", false, s);  // Refresh
    drawButton(kPlayRect, SettingsControl::GamePlay, L"", L"Play", true, s);      // Play
    drawNote(kGameNote, s.gameNote, kTextDim);
}

void SettingsPanel::drawOverlayTab(const State& s) {
    drawToggle(kOvHandsFree, SettingsControl::HandsFree, L"Hands-free mode", s.handsFree && s.handsFreeSupported, s,
               s.handsFreeSupported ? L"Look to point, use both volume buttons" : s.handsFreeNote.c_str(), s.handsFreeSupported);
    drawNote(kOvHandsFreeText,
             L"Press both volume buttons: click where you look.\n"
             L"Hold them 1 s: show or hide the overlay. While it's hidden, a press shows it.\n"
             L"Hold them 2 s: hold down. Drag a slider, move a widget or a window, or hold the mouse button on a screen.\n"
             L"The controllers take over again as soon as you use them.",
             s.handsFreeSupported ? kTextDim : kTextOff);
    drawToggle(kOvScreens, SettingsControl::ScreensToView, L"Screens to you", s.screensToView, s,
               L"Each time the overlay shows");
    drawNote(kOvScreensText,
             L"Not a recenter: only the screens and the toolbar come to where you look. Widgets and windows stay where they "
             L"are. Recenter (or holding Home) moves everything.",
             kTextDim);
    drawToggle(kOvRepair, SettingsControl::AutoRepair, L"Stay installed", s.autoRepair && s.autoRepairEnabled, s,
               L"After Pimax Play updates", s.autoRepairEnabled);
    drawNote(kOvRepairText,
             s.autoRepairNote.empty()
                 ? L"A Pimax Play update can put Pimax's own overlay back. A task checks every 10 minutes and links "
                   L"PVRBetterOverlay in again. Switched off, Pimax's overlay stays until you run install.cmd."
                 : s.autoRepairNote,
             s.autoRepairNote.empty() ? kTextDim : kWarn);
}

void SettingsPanel::drawRecording(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    // Next to the page title: whose settings these are, or a warning.
    if (!s.recordingNote.empty()) {
        brush->SetColor(s.recordingNoteWarn ? kWarn : kTextDim);
        d2d->DrawText(s.recordingNote.c_str(), static_cast<UINT32>(s.recordingNote.size()), m_noteRightFormat.get(), kRecNote,
                      brush);
    }
    drawChoice(kRecRow[0], SettingsControl::RecResolution, L"Resolution", s.recResolution, s);
    drawChoice(kRecRow[1], SettingsControl::RecAspect, L"Aspect ratio", s.recAspect, s);
    drawChoice(kRecRow[2], SettingsControl::RecEye, L"Eye", s.recEye, s);
    drawChoice(kRecRow[3], SettingsControl::RecFps, L"Frame rate", s.recFps, s);
    drawSlider(kRecRow[4], SettingsControl::RecBitrate, L"Bitrate", s.recBitrate, s.recBitrateText, s);
    drawToggle(kRecRow[5], SettingsControl::RecMic, L"Microphone", s.recMic, s, L"Your voice, with the game's sound");
    drawToggle(kRecRow[6], SettingsControl::RecWatermark, L"Watermark", s.recWatermark, s, L"\u201CPimax EVO\u201D in the video");
    drawChoice(kRecRow[7], SettingsControl::ShotEye, L"Screenshot", s.shotEye, s);
    drawChoice(kRecRow[8], SettingsControl::ShotFormat, L"Image format", s.shotFormat, s);
}

void SettingsPanel::drawShortcuts(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    brush->SetColor(kTextDim);
    const D2D1_RECT_F header{0, kScHeaderTop, 0, kScHeaderBottom};
    d2d->DrawText(L"Action", 6, m_columnFormat.get(), {kScNameLeft, header.top, kScFieldLeft[0] - 20, header.bottom}, brush);
    d2d->DrawText(L"Keyboard", 8, m_columnFormat.get(), {kScFieldLeft[0] + 10, header.top, kScFieldRight[0], header.bottom},
                  brush);
    {
        // "Alternative" with what it takes, smaller.
        winrt::com_ptr<IDWriteTextLayout> layout;
        const std::wstring text = L"Alternative  key, wheel or gamepad";
        m_surface.dwrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), m_columnFormat.get(),
                                             kScFieldRight[1] - kScFieldLeft[1] - 10, header.bottom - header.top, layout.put());
        layout->SetFontSize(24, {12, static_cast<UINT32>(text.size()) - 12});
        layout->SetFontWeight(DWRITE_FONT_WEIGHT_NORMAL, {12, static_cast<UINT32>(text.size()) - 12});
        d2d->DrawTextLayout({kScFieldLeft[1] + 10, header.top}, layout.get(), brush);
    }

    for (int row = 0; row < static_cast<int>(s.shortcuts.size()); ++row) {
        const auto& r = s.shortcuts[row];
        const D2D1_RECT_F first = shortcutField(row, 0);
        brush->SetColor(kText);
        d2d->DrawText(r.name.c_str(), static_cast<UINT32>(r.name.size()), m_listFormat.get(),
                      {kScNameLeft, first.top, kScFieldLeft[0] - 20, first.bottom}, brush);
        for (int column = 0; column < 2; ++column) {
            const D2D1_RECT_F field = shortcutField(row, column);
            const int index = row * 2 + column;
            const bool capturing = s.captureRow == row && s.captureColumn == column;
            const bool set = !r.keys[column].empty();
            const bool hover = s.hover.control == SettingsControl::ShortcutField && s.hover.index == index;
            const bool pressed = s.pressed.control == SettingsControl::ShortcutField && s.pressed.index == index;
            D2D1_COLOR_F fill{1, 1, 1, hover ? 0.13f : 0.06f};
            if (capturing) fill = {kAccent.r, kAccent.g, kAccent.b, 0.22f};
            if (pressed) fill = {kAccent.r, kAccent.g, kAccent.b, 0.45f};
            brush->SetColor(fill);
            d2d->FillRoundedRectangle({field, 16, 16}, brush);
            if (capturing) {
                brush->SetColor(kAccent);
                d2d->DrawRoundedRectangle({{field.left + 1.5f, field.top + 1.5f, field.right - 1.5f, field.bottom - 1.5f}, 15, 15},
                                          brush, 3);
            }
            const D2D1_RECT_F text{field.left + 22, field.top, field.right - (set && !capturing ? 70 : 18), field.bottom};
            if (capturing) {
                const wchar_t* prompt = column == 0 ? L"Press a key…" : L"Press a key or button…";
                brush->SetColor(kHighlight);
                d2d->DrawText(prompt, static_cast<UINT32>(wcslen(prompt)), m_listFormat.get(), text, brush);
            } else if (set) {
                brush->SetColor(r.missing[column] ? kTextDim : kText);
                d2d->DrawText(r.keys[column].c_str(), static_cast<UINT32>(r.keys[column].size()), m_listFormat.get(), text, brush);
                const D2D1_RECT_F x = shortcutClear(field);
                const bool xHover = s.hover.control == SettingsControl::ShortcutClear && s.hover.index == index;
                const bool xPressed = s.pressed.control == SettingsControl::ShortcutClear && s.pressed.index == index;
                if (xHover || xPressed) {
                    brush->SetColor(xPressed ? D2D1_COLOR_F{kError.r, kError.g, kError.b, 0.45f} : D2D1_COLOR_F{1, 1, 1, 0.14f});
                    d2d->FillRoundedRectangle({x, 12, 12}, brush);
                }
                brush->SetColor(xHover || xPressed ? kText : kTextDim);
                d2d->DrawText(L"\uE711", 1, m_smallIconFormat.get(), x, brush);  // Cancel (X)
            } else {
                brush->SetColor(kTextOff);
                d2d->DrawText(L"Not set", 7, m_listFormat.get(), text, brush);
            }
        }
    }
    drawNote(kScNote, s.shortcutNote, s.shortcutNoteWarn ? kWarn : kTextDim);
}

void SettingsPanel::drawUpdates(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    const std::wstring title = L"PVRBetterOverlay " + s.version;
    brush->SetColor(kText);
    d2d->DrawText(title.c_str(), static_cast<UINT32>(title.size()), m_headFormat.get(), kVersionRect, brush);
    brush->SetColor(s.updateTone == 1 ? kHighlight : s.updateTone == 2 ? kError : kTextDim);
    d2d->DrawText(s.updateLine.c_str(), static_cast<UINT32>(s.updateLine.size()), m_labelFormat.get(), kUpdateLineRect, brush);

    if (s.updateProgress >= 0) {
        const float left = kLabelLeft, right = kValueRight;
        brush->SetColor({1, 1, 1, 0.16f});
        d2d->FillRoundedRectangle({{left, kProgressY - 7, right, kProgressY + 7}, 7, 7}, brush);
        brush->SetColor(kAccent);
        const float fill = left + (right - left) * std::clamp(s.updateProgress, 0, 100) / 100.0f;
        d2d->FillRoundedRectangle({{left, kProgressY - 7, std::max(fill, left + 14), kProgressY + 7}, 7, 7}, brush);
    } else if (!s.updateNote.empty()) {
        brush->SetColor(kTextDim);
        d2d->DrawText(s.updateNote.c_str(), static_cast<UINT32>(s.updateNote.size()), m_noteFormat.get(), kUpdateNoteRect,
                      brush);
    }

    if (!s.updateNotes.empty()) {
        brush->SetColor(kText);
        d2d->DrawText(s.notesTitle.c_str(), static_cast<UINT32>(s.notesTitle.size()), m_titleFormat.get(),
                      {kLabelLeft, kNotesTop, kValueRight, kNotesTop + 56}, brush);
        // Every line in full (long ones wrap); the list scrolls with the stick when it doesn't fit.
        const float scroll = std::clamp(s.notesScroll, 0.0f, m_notesMaxScroll);
        const float textLeft = kLabelLeft + 10, textRight = kValueRight - 30;  // room for the scroll bar
        d2d->PushAxisAlignedClip({0, kNotesListTop, kContentW, kNotesListBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
        brush->SetColor(kTextDim);
        float y = kNotesListTop - scroll;
        for (const auto& line : s.updateNotes) {
            winrt::com_ptr<IDWriteTextLayout> layout;
            m_surface.dwrite()->CreateTextLayout(line.c_str(), static_cast<UINT32>(line.size()), m_paraFormat.get(),
                                                 textRight - textLeft, 2000, layout.put());
            DWRITE_TEXT_METRICS m{};
            layout->GetMetrics(&m);
            if (y + m.height > kNotesListTop && y < kNotesListBottom) d2d->DrawTextLayout({textLeft, y}, layout.get(), brush);
            y += m.height + kNotesLineGap;
        }
        d2d->PopAxisAlignedClip();
        m_notesMaxScroll = std::max(0.0f, y + scroll - kNotesLineGap - kNotesListBottom);
        if (m_notesMaxScroll > 0) {
            const float trackTop = kNotesListTop + 4, trackBottom = kNotesListBottom - 4;
            const float viewFraction = (kNotesListBottom - kNotesListTop) / (kNotesListBottom - kNotesListTop + m_notesMaxScroll);
            const float thumb = std::max(50.0f, (trackBottom - trackTop) * viewFraction);
            const float ty = trackTop + (trackBottom - trackTop - thumb) * (scroll / m_notesMaxScroll);
            brush->SetColor(D2D1_COLOR_F{1, 1, 1, 0.25f});
            d2d->FillRoundedRectangle({{kContentW - 30.0f, ty, kContentW - 20.0f, ty + thumb}, 5, 5}, brush);
        }
    } else {
        m_notesMaxScroll = 0;
    }

    for (const auto& [control, r] : updateButtons(s)) {
        const wchar_t* label = control == SettingsControl::UpdateInstall    ? L"Update now"
                               : control == SettingsControl::UpdateOpenPage ? L"Open download page"
                               : control == SettingsControl::UpdateSkip     ? L"Skip this version"
                               : s.updateAvailable                          ? L"Check again"
                                                                            : L"Check now";
        const bool primary = control == SettingsControl::UpdateInstall || control == SettingsControl::UpdateOpenPage;
        drawButton(r, control, nullptr, label, primary, s, -1, !s.updateBusy);
    }
    drawToggle(kUpdateAutoRow, SettingsControl::UpdateAuto, L"Check automatically", s.updateAuto, s,
               L"Looks for new releases on GitHub");
}

void SettingsPanel::drawTips(const State& s) {
    auto* d2d = m_surface.d2d();
    auto* brush = m_surface.brush();
    struct Section {
        const wchar_t* title;
        std::vector<const wchar_t*> lines;
    };
    const Section left[] = {
        {L"Keyboard",
         {L"Pull the trigger on a key to press it; keep holding to hold it (letters and arrows repeat).",
          L"One capital: pull the trigger on Shift, move to the letter, let go. Works with Ctrl / Alt too.",
          s.viveControllers ? L"Press the trackpad's center on a key to latch it down; again to let go. Latch Ctrl and "
                              L"Shift, then press Esc for Ctrl+Shift+Esc."
                            : L"Click the stick on a key to latch it down; click it again to let go. Latch Ctrl and Shift, "
                              L"then press Esc for Ctrl+Shift+Esc.",
          L"The globe key switches to the next input language (like Win+Space).",
          L"Latched keys let go when the keyboard closes or the overlay hides."}},
        {L"Without controllers",
         {L"Shortcuts: a key, or a wheel, button box or gamepad button, for showing the overlay, recentering and more. "
          L"They work over games too.",
          L"Hands-free mode (Overlay tab): look to point, press both volume buttons to click. Hold 1 s to show or hide "
          L"the overlay, 2 s to drag."}},
    };
    const Section right[] = {
        {L"Controllers",
         {s.viveControllers ? L"Point + trigger: click and drag. Menu button: right click. Press the trackpad's edge: scroll."
                            : L"Point + trigger: click and drag. B / Y: right click. Stick: scroll.",
          s.viveControllers ? L"Grip + trackpad top / bottom: resize all screens. Grip + trackpad left / right: closer / farther."
                            : L"Grip + stick up / down: resize all screens. Grip + stick left / right: closer / farther.",
          L"Moving the physical mouse takes the cursor; turning the controller or clicking takes it back.",
          L"While an administrator window is in front, Windows keeps the cursor and keys from the overlay. "
          L"Click another window with the mouse."}},
        {L"Home button", {L"Press: show / hide the overlay. Hold: recenter the screens, the game and SteamVR."}},
        {L"Pimax settings",
         {L"Quality holds the Pimax EVO profile: switch, save, revert or make a new one right here.",
          L"The gear on a game in Games sets that game's own render quality, Quad Views and more."}},
    };
    // The page scrolls under the title line once it's longer than the sheet.
    constexpr float kTipsTop = 140, kTipsBottom = SettingsPanel::kHeight - 20.0f;
    const float scroll = std::clamp(s.tipsScroll, 0.0f, m_tipsMaxScroll);
    d2d->PushAxisAlignedClip({0, kTipsTop, kContentW, kTipsBottom}, D2D1_ANTIALIAS_MODE_ALIASED);
    float bottom = 0;
    auto column = [&](const Section* sections, size_t count, float x0, float x1) {
        float y = 150 - scroll;
        for (size_t i = 0; i < count; ++i) {
            brush->SetColor(kHighlight);
            const auto* title = sections[i].title;
            d2d->DrawText(title, static_cast<UINT32>(wcslen(title)), m_headFormat.get(), {x0, y, x1, y + 56}, brush);
            y += 62;
            for (const wchar_t* line : sections[i].lines) {
                winrt::com_ptr<IDWriteTextLayout> layout;
                m_surface.dwrite()->CreateTextLayout(line, static_cast<UINT32>(wcslen(line)), m_paraFormat.get(),
                                                     x1 - x0 - 34, 600, layout.put());
                DWRITE_TEXT_METRICS m{};
                layout->GetMetrics(&m);
                brush->SetColor(kAccent);
                d2d->FillEllipse({{x0 + 9, y + 21}, 6, 6}, brush);
                brush->SetColor(kText);
                d2d->DrawTextLayout({x0 + 34, y}, layout.get(), brush);
                y += m.height + 16;
            }
            y += 22;
        }
        bottom = std::max(bottom, y + scroll);
    };
    column(left, std::size(left), 60, 760);
    column(right, std::size(right), 840, 1540);
    d2d->PopAxisAlignedClip();
    m_tipsMaxScroll = std::max(0.0f, bottom - kTipsBottom);
    if (m_tipsMaxScroll > 0) {
        const float trackTop = kTipsTop + 6, trackBottom = kTipsBottom - 6;
        const float viewFraction = (kTipsBottom - kTipsTop) / (kTipsBottom - kTipsTop + m_tipsMaxScroll);
        const float thumb = std::max(60.0f, (trackBottom - trackTop) * viewFraction);
        const float y = trackTop + (trackBottom - trackTop - thumb) * (scroll / m_tipsMaxScroll);
        brush->SetColor(D2D1_COLOR_F{1, 1, 1, 0.25f});
        d2d->FillRoundedRectangle({{kContentW - 30.0f, y, kContentW - 20.0f, y + thumb}, 5, 5}, brush);
    }
}

bool SettingsPanel::update(const State& state) {
    if (m_hasImage && state == m_drawn) return true;
    draw(state);
    if (!m_surface.endDraw()) return m_hasImage;
    m_drawn = state;
    m_hasImage = true;
    return true;
}

ID3D11Texture2D* SettingsPanel::drawPreview(const State& state) {
    draw(state);
    m_surface.endDraw();
    return m_surface.canvas();
}

}  // namespace pd
