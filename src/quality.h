#pragma once

// Headset image and performance settings, Pimax EVO profiles and per-game settings, done the way Pimax EVO
// does them (see pimaxconfig.h). Everything runs as jobs on GameLibrary's service thread; the UI reads
// snapshots.
//
// Global settings are Pimax's live settings. With Pimax EVO they belong to the active profile: changing one
// marks the profile modified (live values differ from the saved ones) until it is saved or reverted. On
// EVO's built-in Default profile, changes are also recorded in EVO's staging patch, as EVO does, so EVO
// shows them as unsaved too. Older Pimax Play services have no profiles; the settings still work.
//
// Per-game settings are Pimax's per-app config, applied by Pimax when it starts the game (Pimax EVO, Pimax
// Play or this overlay's Games). A game without its own settings is shown with the global ones and isn't read
// through the service: that would make the service save a copy of all global settings for it.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "games.h"

namespace pd {

struct ProfileInfo {
    std::string id;
    std::wstring title;  // display title ("Default" for EVO's built-in one)
    bool isDefault() const { return id == "default"; }
    bool operator==(const ProfileInfo&) const = default;
};

struct QualityState {
    bool loaded = false;  // first read done
    bool valid = false;   // Pimax's service answered

    // Headset image
    int brightness = 100;
    bool dimmingSupported = false;
    float dimming = 1.0f;          // 0..1
    bool dimmingLocked = false;    // trial expired
    std::wstring dimmingNote;      // trial time left / expired

    // Performance
    int renderLevel = 3;           // -1 auto, 0..2 presets, 3 custom
    float renderRate = 1.0f;
    bool quadSupported = true;
    bool quadBlocked = false;      // FOV cropping is on; EVO turns it off before Quad Views
    int quadLevel = -1;            // -1 off, else preset (5 = custom from EVO)
    bool centerSupported = true;
    int centerLevel = -1;          // -1 off
    bool aswAvailable = true;
    bool smartSmoothing = false;

    // Profiles (Pimax EVO)
    bool profilesAvailable = false;
    std::vector<ProfileInfo> profiles;
    std::string currentId;
    bool modified = false;
    bool busy = false;             // switching / saving
    std::wstring message;          // result of the last profile action
    bool messageError = false;

    bool currentIsDefault() const { return currentId == "default"; }
    std::wstring currentTitle() const;
    bool operator==(const QualityState&) const = default;
};

struct GameQuality {
    std::wstring gameId;
    bool loaded = false;
    bool valid = false;
    bool ownSettings = false;  // Pimax has settings of this game's own (else it launches with the global ones)
    int renderLevel = -1;  // -1 auto, 0..2 presets, 3 custom
    float renderRate = 1.0f;
    int quadLevel = -1;
    int centerLevel = -1;
    bool smartSmoothing = false;
    bool halfRate = false;
    bool centerSupported = true;
    bool aswAvailable = true;
    bool operator==(const GameQuality&) const = default;
};

class QualitySettings {
public:
    explicit QualitySettings(GameLibrary& service);

    void refresh();  // async
    QualityState state() const;

    void setBrightness(int value);
    void setLocalDimming(float value);
    void setRenderRate(float rate);
    void setQuadViews(int level);
    void setCenterRendering(int level);
    void setSmartSmoothing(bool on);

    // Profiles. Switching applies the profile's settings and makes it EVO's active profile.
    void switchProfile(const std::string& id);
    void saveProfile();    // live values into the active profile (not the Default one)
    void revertProfile();  // back to the active profile's saved values
    void createProfile(const std::wstring& name);  // from the live values, then active
    void deleteProfile(const std::string& id);     // not the Default or the active one (as in EVO)
    void clearMessage();

    // Per-game settings of one game at a time.
    void loadGame(const std::wstring& gameId);
    GameQuality game() const;
    void setGameRenderLevel(int level);
    void setGameRenderRate(float rate);
    void setGameQuadViews(int level);
    void setGameCenterRendering(int level);
    void setGameSmartSmoothing(bool on);
    void setGameHalfRate(bool on);
    void resetGame();

    struct Shared;

private:
    void post(std::function<void(PiService&, Shared&)> job, const std::string& coalesceKey = {});
    void postGame(std::function<void(PiService&, Shared&, const std::string& gameId)> job, const std::string& coalesceKey = {});

    GameLibrary& m_service;
    std::shared_ptr<Shared> m_shared;
};

}  // namespace pd
