#include "games.h"

#include <shellapi.h>
#include <urlmon.h>

#include <algorithm>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "log.h"

namespace pd {

using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

namespace {
std::string toUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring getString(const JsonObject& o, const wchar_t* key) {
    if (!o.HasKey(key)) return {};
    const auto v = o.GetNamedValue(key);
    return v.ValueType() == JsonValueType::String ? std::wstring(v.GetString()) : std::wstring();
}

int64_t getNumber(const JsonObject& o, const wchar_t* key) {
    if (!o.HasKey(key)) return 0;
    const auto v = o.GetNamedValue(key);
    return v.ValueType() == JsonValueType::Number ? static_cast<int64_t>(v.GetNumber()) : 0;
}

JsonObject parse(const std::vector<char>& buffer) {
    const std::string text(buffer.data(), strnlen(buffer.data(), buffer.size()));
    return JsonObject::Parse(winrt::to_hstring(text));
}
}  // namespace

GameLibrary::GameLibrary() : m_thread([this] { worker(); }) {}

GameLibrary::~GameLibrary() {
    {
        std::lock_guard lock(m_mutex);
        m_quit = true;
    }
    m_cv.notify_all();
    m_thread.join();
    // The DLL is left loaded on purpose: unloading Pimax's service client mid-process isn't worth the risk.
}

void GameLibrary::refresh() {
    std::lock_guard lock(m_mutex);
    m_commands.push_back({Command::Refresh, {}});
    m_loading = true;
    m_cv.notify_one();
}

void GameLibrary::launch(const std::wstring& id) {
    std::lock_guard lock(m_mutex);
    m_commands.push_back({Command::Launch, id});
    m_cv.notify_one();
}

std::vector<Game> GameLibrary::games(uint64_t* version) const {
    std::lock_guard lock(m_mutex);
    if (version) *version = m_version;
    return m_games;
}

bool GameLibrary::loading() const {
    std::lock_guard lock(m_mutex);
    return m_loading;
}

void GameLibrary::worker() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    for (;;) {
        Command cmd;
        {
            std::unique_lock lock(m_mutex);
            m_cv.wait(lock, [this] { return m_quit || !m_commands.empty(); });
            if (m_quit) return;
            cmd = m_commands.front();
            m_commands.pop_front();
        }
        try {
            if (cmd.kind == Command::Refresh) {
                auto list = fetchList();
                {
                    std::lock_guard lock(m_mutex);
                    m_games = std::move(list);
                    ++m_version;
                    m_loading = false;
                }
                fetchCovers();  // names show right away; covers fill in as they arrive
            } else if (cmd.kind == Command::Run) {
                cmd.job(ensureService() ? &m_service : nullptr);
            } else {
                Game game;
                {
                    std::lock_guard lock(m_mutex);
                    auto it = std::find_if(m_games.begin(), m_games.end(), [&](const Game& g) { return g.id == cmd.id; });
                    if (it != m_games.end()) game = *it;
                }
                if (!startViaService(cmd.id) && !game.route.empty()) startDirectly(game);
            }
        } catch (const winrt::hresult_error& e) {
            LOG("games: error 0x%08lx %ls", static_cast<unsigned long>(e.code()), e.message().c_str());
            std::lock_guard lock(m_mutex);
            m_loading = false;
        }
    }
}

bool GameLibrary::ensureService() { return m_service.connect(); }

void GameLibrary::post(Job job, const std::string& coalesceKey) {
    std::lock_guard lock(m_mutex);
    if (!coalesceKey.empty()) {
        for (auto& c : m_commands) {
            if (c.kind == Command::Run && c.coalesceKey == coalesceKey) {
                c.job = std::move(job);
                return;
            }
        }
    }
    m_commands.push_back({Command::Run, {}, std::move(job), coalesceKey});
    m_cv.notify_one();
}

std::vector<Game> GameLibrary::fetchList() {
    std::vector<Game> out;
    if (!ensureService()) return out;

    std::vector<char> probe(1024, 0);
    int r = m_service.getAppList("{\"page\":0,\"pageSize\":0}", probe.data(), static_cast<int>(probe.size()));
    if (r != 0) {
        LOG("games: GetAppList probe -> %d", r);
        return out;
    }
    const JsonObject info = parse(probe);
    const int64_t total = getNumber(info, L"totalCount");
    const int64_t bytes = getNumber(info, L"arrayBytes");
    if (total <= 0) {
        LOG("games: no apps");
        return out;
    }

    std::vector<char> buffer(static_cast<size_t>(bytes) + 1024, 0);
    const std::string params = "{\"page\":1,\"pageSize\":" + std::to_string(total) + "}";
    r = m_service.getAppList(params.c_str(), buffer.data(), static_cast<int>(buffer.size()));
    if (r != 0) {
        LOG("games: GetAppList -> %d", r);
        return out;
    }
    const auto list = parse(buffer).GetNamedArray(L"list");
    for (const auto& item : list) {
        if (item.ValueType() != JsonValueType::Object) continue;
        const auto o = item.GetObject();
        Game g;
        g.id = getString(o, L"id");
        g.name = getString(o, L"name");
        g.route = getString(o, L"route");
        g.source = getString(o, L"source");
        g.icon = getString(o, L"icon");
        g.lastPlayed = getNumber(o, L"play_time");
        if (!g.id.empty() && !g.name.empty()) out.push_back(std::move(g));
    }
    // Most recently played first, like a launcher should.
    std::stable_sort(out.begin(), out.end(), [](const Game& a, const Game& b) { return a.lastPlayed > b.lastPlayed; });
    LOG("games: %zu apps", out.size());
    for (const auto& g : out) LOG("  %ls  \"%ls\"  [%ls]", g.id.c_str(), g.name.c_str(), g.source.c_str());
    return out;
}

void GameLibrary::fetchCovers() {
    const std::wstring dir = appDataDir() + L"\\covers";
    CreateDirectoryW(dir.c_str(), nullptr);

    std::vector<std::pair<std::wstring, std::wstring>> todo;  // id, icon
    {
        std::lock_guard lock(m_mutex);
        for (const auto& g : m_games) {
            if (g.coverPath.empty() && !g.icon.empty()) todo.emplace_back(g.id, g.icon);
        }
    }
    for (const auto& [id, icon] : todo) {
        std::wstring path;
        if (icon.rfind(L"file:///", 0) == 0) {
            path = icon.substr(8);
            std::replace(path.begin(), path.end(), L'/', L'\\');
        } else if (icon.rfind(L"http", 0) == 0) {
            path = dir + L"\\" + id + L".jpg";
            if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
                const HRESULT hr = URLDownloadToFileW(nullptr, icon.c_str(), path.c_str(), 0, nullptr);
                if (FAILED(hr)) {
                    LOG("games: cover download failed for %ls (0x%08lx)", id.c_str(), hr);
                    DeleteFileW(path.c_str());
                    continue;
                }
            }
        }
        if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;

        std::lock_guard lock(m_mutex);
        for (auto& g : m_games) {
            if (g.id == id) g.coverPath = path;
        }
        ++m_version;
    }
}

bool GameLibrary::startViaService(const std::wstring& id) {
    if (!ensureService()) return false;
    const std::string params = "{\"id\":\"" + toUtf8(id) + "\"}";
    const int r = m_service.startApp(params.c_str());
    LOG("games: PiService_StartApp(%ls) -> %d", id.c_str(), r);
    return r == 0;
}

void GameLibrary::startDirectly(const Game& game) {
    // Fallback without Pimax's per-game profile, e.g. if Pimax's service isn't running.
    LOG("games: launching %ls directly via %ls (Pimax profile not applied)", game.id.c_str(), game.route.c_str());
    ShellExecuteW(nullptr, L"open", game.route.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace pd
