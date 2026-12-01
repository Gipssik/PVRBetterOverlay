#pragma once

// The VR game library, through Pimax's own service API (PiPlayService.dll), the same calls Pimax Play
// makes: PiService_GetAppList for the list and PiService_StartApp to launch. Launching that way lets the
// Pimax service apply the game's per-app profile exactly as when you press Play in Pimax Play.
//
// The DLL is only ever called from one worker thread (it keeps per-thread buffers and can block).

#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pd {

struct Game {
    std::wstring id;      // e.g. steam.app.2399420, ocs.1368187813209608
    std::wstring name;
    std::wstring route;   // steam://launch/<id>/VR or an exe path
    std::wstring source;  // steam, oculus, ...
    std::wstring icon;    // URL or file:/// path of the cover image
    std::wstring coverPath;  // local cover file once available (downloaded into the cache if needed)
    int64_t lastPlayed = 0;
};

// Pimax Play's global headset settings (what its Display / Performance pages write), via the same service.
struct HeadsetSettings {
    bool valid = false;
    int brightness = 0;          // piplay_screen_brightness, 0..100 (applies live)
    float renderQuality = 1.0f;  // runtime_pixels_per_display_pixel_rate (games started afterwards)
    bool smartSmoothing = false; // runtime_dbg_asw_enable
    bool foveated = false;       // runtime_enable_foveated_rendering
    bool operator==(const HeadsetSettings&) const = default;
};

// Also hosts the headset settings: they go through the same Pimax service connection and worker thread.
class GameLibrary {
public:
    GameLibrary();
    ~GameLibrary();
    GameLibrary(const GameLibrary&) = delete;
    GameLibrary& operator=(const GameLibrary&) = delete;

    void refresh();                      // async
    void launch(const std::wstring& id);  // async

    // Snapshot of the list; `version` changes whenever the list does.
    std::vector<Game> games(uint64_t* version = nullptr) const;
    bool loading() const;

    void readHeadsetSettings();  // async; result via headsetSettings()
    HeadsetSettings headsetSettings() const;
    void setBrightness(int value);
    void setRenderQuality(float value);
    void setSmartSmoothing(bool on);
    void setFoveated(bool on);

private:
    struct Command {
        enum Kind { Refresh, Launch, ReadSettings, WriteInt, WriteAppInt, WriteAppFloat } kind;
        std::wstring id;  // game id for Launch
        std::string key;  // config key for writes
        double value = 0;
    };
    void queueWrite(Command::Kind kind, const char* key, double value);
    void readSettingsNow();

    void worker();
    bool ensureService();
    std::vector<Game> fetchList();
    void fetchCovers();
    bool startViaService(const std::wstring& id);
    void startDirectly(const Game& game);

    using InitFn = int (*)();
    using GetAppListFn = int (*)(const char* param, char* buffer, int size);
    using StartAppFn = int (*)(const char* param);
    using RefreshFn = int (*)();
    using GetIntFn = int (*)(char* key, int* ret);
    using SetIntFn = int (*)(char* key, int value);
    using GetAppIntFn = int (*)(const char* appId, char* key, int* ret);
    using SetAppIntFn = int (*)(const char* appId, char* key, int value);
    using GetAppFloatFn = int (*)(const char* appId, char* key, float* ret);
    using SetAppFloatFn = int (*)(const char* appId, char* key, float value);
    GetIntFn m_getInt = nullptr;
    SetIntFn m_setInt = nullptr;
    GetAppIntFn m_getAppInt = nullptr;
    SetAppIntFn m_setAppInt = nullptr;
    GetAppFloatFn m_getAppFloat = nullptr;
    SetAppFloatFn m_setAppFloat = nullptr;
    HeadsetSettings m_headset;

    HMODULE m_dll = nullptr;
    InitFn m_init = nullptr;
    GetAppListFn m_getAppList = nullptr;
    StartAppFn m_startApp = nullptr;
    RefreshFn m_refreshList = nullptr;
    bool m_serviceReady = false;

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<Command> m_commands;
    std::vector<Game> m_games;
    uint64_t m_version = 0;
    bool m_loading = false;
    bool m_quit = false;
    std::thread m_thread;
};

}  // namespace pd
