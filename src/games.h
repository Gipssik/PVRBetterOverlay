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
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "piservice.h"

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

// Owns the Pimax service connection and its worker thread; QualitySettings runs its jobs here too (post).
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

    // Runs `job` on the service thread; `service` is null if Pimax's service can't be reached. Jobs with
    // the same non-empty `coalesceKey` replace a pending one (slider drags).
    using Job = std::function<void(PiService* service)>;
    void post(Job job, const std::string& coalesceKey = {});

private:
    struct Command {
        enum Kind { Refresh, Launch, Run } kind;
        std::wstring id;  // game id for Launch
        Job job;
        std::string coalesceKey;
    };

    void worker();
    bool ensureService();
    std::vector<Game> fetchList();
    void fetchCovers();
    bool startViaService(const std::wstring& id);
    void startDirectly(const Game& game);

    PiService m_service;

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
