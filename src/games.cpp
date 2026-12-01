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
std::wstring pimaxRuntimeDir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Pimax", L"RuntimePath", RRF_RT_REG_SZ, nullptr, buf, &size) ==
        ERROR_SUCCESS) {
        return buf;
    }
    return L"C:\\Program Files\\Pimax\\Runtime";
}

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
            } else if (cmd.kind == Command::ReadSettings) {
                readSettingsNow();
            } else if (cmd.kind == Command::WriteInt || cmd.kind == Command::WriteAppInt ||
                       cmd.kind == Command::WriteAppFloat) {
                if (ensureService()) {
                    char* key = cmd.key.data();
                    int r = -1;
                    if (cmd.kind == Command::WriteInt && m_setInt) {
                        r = m_setInt(key, static_cast<int>(cmd.value));
                    } else if (cmd.kind == Command::WriteAppInt && m_setAppInt) {
                        r = m_setAppInt("global", key, static_cast<int>(cmd.value));
                    } else if (cmd.kind == Command::WriteAppFloat && m_setAppFloat) {
                        r = m_setAppFloat("global", key, static_cast<float>(cmd.value));
                    }
                    LOG("settings: %s = %g -> %d", cmd.key.c_str(), cmd.value, r);
                }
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

bool GameLibrary::ensureService() {
    if (m_serviceReady) return true;
    if (!m_dll) {
        const std::wstring path = pimaxRuntimeDir() + L"\\PiPlayService.dll";
        // Altered search path: its dependencies live next to it in Pimax's Runtime folder.
        m_dll = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!m_dll) {
            LOG("games: cannot load %ls (error %lu)", path.c_str(), GetLastError());
            return false;
        }
        m_init = reinterpret_cast<InitFn>(GetProcAddress(m_dll, "PiServiceInit"));
        m_getAppList = reinterpret_cast<GetAppListFn>(GetProcAddress(m_dll, "PiService_GetAppList"));
        m_startApp = reinterpret_cast<StartAppFn>(GetProcAddress(m_dll, "PiService_StartApp"));
        m_refreshList = reinterpret_cast<RefreshFn>(GetProcAddress(m_dll, "PiService_RefreshAppList"));
        m_getInt = reinterpret_cast<GetIntFn>(GetProcAddress(m_dll, "PiService_GetIntConfig"));
        m_setInt = reinterpret_cast<SetIntFn>(GetProcAddress(m_dll, "PiService_SetIntConfig"));
        m_getAppInt = reinterpret_cast<GetAppIntFn>(GetProcAddress(m_dll, "PiService_GetAppIntConfig"));
        m_setAppInt = reinterpret_cast<SetAppIntFn>(GetProcAddress(m_dll, "PiService_SetAppIntConfig"));
        m_getAppFloat = reinterpret_cast<GetAppFloatFn>(GetProcAddress(m_dll, "PiService_GetAppFloatConfig"));
        m_setAppFloat = reinterpret_cast<SetAppFloatFn>(GetProcAddress(m_dll, "PiService_SetAppFloatConfig"));
        if (!m_init || !m_getAppList || !m_startApp) {
            LOG("games: PiPlayService.dll is missing expected exports");
            return false;
        }
    }
    // Pimax Play retries this too; the service may still be starting.
    for (int attempt = 1; attempt <= 5; ++attempt) {
        const int r = m_init();
        if (r == 0) {
            m_serviceReady = true;
            LOG("games: Pimax service connected");
            return true;
        }
        LOG("games: PiServiceInit -> %d (attempt %d)", r, attempt);
        Sleep(500);
    }
    return false;
}

std::vector<Game> GameLibrary::fetchList() {
    std::vector<Game> out;
    if (!ensureService()) return out;

    std::vector<char> probe(1024, 0);
    int r = m_getAppList("{\"page\":0,\"pageSize\":0}", probe.data(), static_cast<int>(probe.size()));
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
    r = m_getAppList(params.c_str(), buffer.data(), static_cast<int>(buffer.size()));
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

void GameLibrary::readHeadsetSettings() {
    std::lock_guard lock(m_mutex);
    m_commands.push_back({Command::ReadSettings, {}, {}, 0});
    m_cv.notify_one();
}

HeadsetSettings GameLibrary::headsetSettings() const {
    std::lock_guard lock(m_mutex);
    return m_headset;
}

void GameLibrary::queueWrite(Command::Kind kind, const char* key, double value) {
    std::lock_guard lock(m_mutex);
    // Slider drags produce many writes: keep only the newest pending value per key.
    for (auto& c : m_commands) {
        if (c.kind == kind && c.key == key) {
            c.value = value;
            return;
        }
    }
    m_commands.push_back({kind, {}, key, value});
    m_cv.notify_one();
}

void GameLibrary::setBrightness(int value) {
    {
        std::lock_guard lock(m_mutex);
        m_headset.brightness = value;
    }
    queueWrite(Command::WriteInt, "piplay_screen_brightness", value);
}

void GameLibrary::setRenderQuality(float value) {
    {
        std::lock_guard lock(m_mutex);
        m_headset.renderQuality = value;
    }
    // Same pair Pimax Play writes for a custom render resolution (quality level 3 = custom).
    queueWrite(Command::WriteAppFloat, "runtime_pixels_per_display_pixel_rate", value);
    queueWrite(Command::WriteAppInt, "piplay_display_quality_level", 3);
}

void GameLibrary::setSmartSmoothing(bool on) {
    {
        std::lock_guard lock(m_mutex);
        m_headset.smartSmoothing = on;
    }
    queueWrite(Command::WriteAppInt, "runtime_dbg_asw_enable", on ? 1 : 0);
}

void GameLibrary::setFoveated(bool on) {
    {
        std::lock_guard lock(m_mutex);
        m_headset.foveated = on;
    }
    queueWrite(Command::WriteAppInt, "runtime_enable_foveated_rendering", on ? 1 : 0);
}

void GameLibrary::readSettingsNow() {
    if (!ensureService() || !m_getInt || !m_getAppInt || !m_getAppFloat) return;
    HeadsetSettings s;
    int brightness = 0, asw = 0, foveated = 0;
    float quality = 1.0f;
    char kBrightness[] = "piplay_screen_brightness";
    char kQuality[] = "runtime_pixels_per_display_pixel_rate";
    char kAsw[] = "runtime_dbg_asw_enable";
    char kFoveated[] = "runtime_enable_foveated_rendering";
    const bool ok = m_getInt(kBrightness, &brightness) == 0 && m_getAppFloat("global", kQuality, &quality) == 0 &&
                    m_getAppInt("global", kAsw, &asw) == 0 && m_getAppInt("global", kFoveated, &foveated) == 0;
    s.valid = ok;
    s.brightness = brightness;
    s.renderQuality = quality;
    s.smartSmoothing = asw != 0;
    s.foveated = foveated != 0;
    LOG("settings: read %s brightness=%d quality=%.2f asw=%d foveated=%d", ok ? "ok" : "FAILED", brightness, quality,
        asw, foveated);
    std::lock_guard lock(m_mutex);
    m_headset = s;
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
    const int r = m_startApp(params.c_str());
    LOG("games: PiService_StartApp(%ls) -> %d", id.c_str(), r);
    return r == 0;
}

void GameLibrary::startDirectly(const Game& game) {
    // Fallback without Pimax's per-game profile, e.g. if Pimax's service isn't running.
    LOG("games: launching %ls directly via %ls (Pimax profile not applied)", game.id.c_str(), game.route.c_str());
    ShellExecuteW(nullptr, L"open", game.route.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace pd
