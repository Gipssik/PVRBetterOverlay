#include "quality.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "log.h"
#include "pimaxconfig.h"

namespace pd {

namespace px = pimax;
using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

std::wstring QualityState::currentTitle() const {
    for (const auto& p : profiles) {
        if (p.id == currentId) return p.title;
    }
    return currentId.empty() ? std::wstring() : px::displayTitle(currentId, {});
}

struct QualitySettings::Shared {
    std::mutex mutex;
    QualityState state;
    GameQuality game;
    // Service thread only.
    std::map<std::string, double> live;   // raw values of the keys the overlay shows
    std::map<std::string, double> saved;  // the same keys in the active profile
    bool backedUp = false;
    // Optimistic UI edits: a read made for an older edit doesn't overwrite values the user changed since.
    uint64_t edits = 0;   // UI thread, under the mutex
    uint64_t jobGen = 0;  // edits when the running job was posted (service thread)
};

namespace {
constexpr const char* kGlobal = "global";

// The keys the overlay changes; "modified" compares these with the active profile.
struct ManagedKey {
    const char* key;
    px::Scope scope;
};
constexpr ManagedKey kManaged[] = {
    {px::kBrightness, px::Scope::Int},           {px::kLocalDimming, px::Scope::Float},
    {px::kRenderLevel, px::Scope::GlobalAppInt}, {px::kRenderRate, px::Scope::GlobalAppFloat},
    {px::kQuadViewsOn, px::Scope::GlobalAppInt}, {px::kQuadViewsLevel, px::Scope::GlobalAppInt},
    {px::kCenterOn, px::Scope::GlobalAppInt},    {px::kCenterLevel, px::Scope::GlobalAppInt},
    {px::kSmartSmoothing, px::Scope::GlobalAppInt},
};

bool isIntScope(px::Scope s) { return s == px::Scope::Int || s == px::Scope::GlobalAppInt; }

std::string toUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::optional<JsonObject> parseObject(const std::optional<std::string>& text) {
    if (!text || text->empty()) return std::nullopt;
    JsonObject o{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(*text), o)) return std::nullopt;
    return o;
}

JsonObject objectOr(const JsonObject& parent, const wchar_t* key) {
    if (parent.HasKey(key) && parent.GetNamedValue(key).ValueType() == JsonValueType::Object) return parent.GetNamedObject(key);
    return JsonObject();
}

std::wstring stringOr(const JsonObject& o, const wchar_t* key, const std::wstring& fallback = {}) {
    if (o.HasKey(key) && o.GetNamedValue(key).ValueType() == JsonValueType::String) return std::wstring(o.GetNamedString(key));
    return fallback;
}

std::optional<double> numberIn(const JsonObject& config, const char* key) {
    const winrt::hstring k = winrt::to_hstring(key);
    if (!config.HasKey(k) || config.GetNamedValue(k).ValueType() != JsonValueType::Number) return std::nullopt;
    return config.GetNamedNumber(k);
}

// `top` over `base` (EVO's system fallback for profiles that don't list every key).
JsonObject merged(const JsonObject& base, const JsonObject& top) {
    JsonObject out;
    for (const auto& kv : base) out.SetNamedValue(kv.Key(), kv.Value());
    for (const auto& kv : top) out.SetNamedValue(kv.Key(), kv.Value());
    return out;
}

std::wstring isoNow() {
    SYSTEMTIME t;
    GetSystemTime(&t);
    wchar_t buf[40];
    swprintf(buf, 40, L"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
             t.wMilliseconds);
    return buf;
}

std::optional<double> readLive(PiService& s, const char* key, px::Scope scope) {
    switch (scope) {
        case px::Scope::Int: if (auto v = s.getInt(key)) return *v; break;
        case px::Scope::Float: if (auto v = s.getFloat(key)) return *v; break;
        case px::Scope::GlobalAppInt: if (auto v = s.getAppInt(kGlobal, key)) return *v; break;
        case px::Scope::GlobalAppFloat: if (auto v = s.getAppFloat(kGlobal, key)) return *v; break;
        default: break;
    }
    return std::nullopt;
}

bool writeNumber(PiService& s, const std::string& key, px::Scope scope, double value) {
    const int i = static_cast<int>(std::lround(value));
    const float f = static_cast<float>(value);
    switch (scope) {
        case px::Scope::Int: return s.setInt(key, i);
        case px::Scope::Float: return s.setFloat(key, f);
        case px::Scope::GlobalAppInt: return s.setAppInt(kGlobal, key, i);
        case px::Scope::GlobalAppFloat: return s.setAppFloat(kGlobal, key, f);
        default: return false;
    }
}

px::Scope managedScope(const std::string& key) {
    for (const auto& m : kManaged) {
        if (key == m.key) return m.scope;
    }
    return px::Scope::Int;
}

std::filesystem::path pimaxDataDir() {
    PWSTR roaming = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming))) return {};
    std::filesystem::path dir = std::filesystem::path(roaming) / L"Pimax";
    CoTaskMemFree(roaming);
    return dir;
}

// Whether Pimax keeps settings of this game's own. Reading a game that has none through the service makes
// it save a full copy of the global settings for the game, which would then stop following global changes;
// such games are shown with the global values instead (as they'd launch with them).
bool hasOwnConfig(const std::string& gameId) {
    const auto dir = pimaxDataDir();
    if (dir.empty()) return true;  // can't tell; reading is what EVO does
    std::error_code ec;
    return std::filesystem::exists(dir / L"AppConfig" / (std::wstring(gameId.begin(), gameId.end()) + L".json"), ec);
}

// Copies Pimax's profile and settings files before the overlay first changes anything, so a bad write can
// always be undone by hand. Keeps the last ten copies.
void backupPimaxConfig(QualitySettings::Shared& sh) {
    if (sh.backedUp) return;
    sh.backedUp = true;
    namespace fs = std::filesystem;
    const fs::path pimax = pimaxDataDir();
    if (pimax.empty()) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[32];
    swprintf(stamp, 32, L"%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const fs::path root = fs::path(appDataDir()) / L"pimax-backup";
    std::error_code ec;
    for (const wchar_t* sub : {L"ConfigProfile", L"AppConfig"}) {
        if (fs::exists(pimax / sub, ec)) {
            fs::create_directories(root / stamp, ec);
            fs::copy(pimax / sub, root / stamp / sub, fs::copy_options::recursive, ec);
            if (ec) LOG("pimax: backup of %ls failed: %s", sub, ec.message().c_str());
        }
    }
    LOG("pimax: backed up Pimax's profiles and settings to %ls", (root / stamp).c_str());
    std::vector<fs::path> old;
    for (const auto& e : fs::directory_iterator(root, ec)) {
        if (e.is_directory()) old.push_back(e.path());
    }
    std::sort(old.begin(), old.end());
    for (size_t i = 0; i + 10 < old.size(); ++i) fs::remove_all(old[i], ec);
}

// Reads everything the UI shows; keeps the profile message/busy flags.
void readAll(PiService& s, QualitySettings::Shared& sh) {
    QualityState st;
    {
        std::lock_guard lock(sh.mutex);
        st.message = sh.state.message;
        st.messageError = sh.state.messageError;
    }
    st.loaded = st.valid = true;
    std::map<std::string, double> live;
    for (const auto& m : kManaged) {
        if (auto v = readLive(s, m.key, m.scope)) live[m.key] = *v;
    }
    auto liveOr = [&](const char* key, double fallback) {
        const auto it = live.find(key);
        return it == live.end() ? fallback : it->second;
    };

    st.brightness = static_cast<int>(std::lround(liveOr(px::kBrightness, 100)));
    st.dimmingSupported = s.getInt(px::kSupportLocalDimming).value_or(0) > 0;
    if (st.dimmingSupported) {
        st.dimming = static_cast<float>(liveOr(px::kLocalDimming, 1.0));
        const int status = s.getInt(px::kLocalDimmingTrialStatus).value_or(-1);
        if (status == 2) {
            st.dimmingLocked = true;
            st.dimmingNote = L"Local dimming trial expired.";
        } else if (status == 0) {
            int64_t left = s.getInt(px::kLocalDimmingTrialTimer).value_or(0);
            if (left > 1000000000) left = std::max<int64_t>(0, left - static_cast<int64_t>(time(nullptr)));
            const int64_t days = left / 86400;
            st.dimmingNote = days > 1 ? L"Local dimming trial: " + std::to_wstring(days) + L" days left."
                                      : L"Local dimming trial: " + std::to_wstring(left % 86400 / 3600) + L" hours left.";
        }
    }
    st.renderLevel = static_cast<int>(liveOr(px::kRenderLevel, 3));
    st.renderRate = static_cast<float>(liveOr(px::kRenderRate, 1.0));
    st.quadSupported = s.getInt(px::kSupportQuadViews).value_or(1) == 1;
    st.quadBlocked = s.getAppInt(kGlobal, px::kFovCropping).value_or(0) == 1;
    const int quadLevel = static_cast<int>(liveOr(px::kQuadViewsLevel, -1));
    st.quadLevel = liveOr(px::kQuadViewsOn, 0) == 1 ? (quadLevel >= 0 ? quadLevel : 1) : -1;
    st.centerSupported = s.getInt(px::kSupportCenter).value_or(1) == 1;
    const int centerLevel = std::clamp(static_cast<int>(liveOr(px::kCenterLevel, 0)), 0, 2);
    st.centerLevel = liveOr(px::kCenterOn, 0) == 1 ? centerLevel : -1;
    st.aswAvailable = s.getInt(px::kSmartSmoothingAvailable).value_or(1) == 1;
    st.smartSmoothing = liveOr(px::kSmartSmoothing, 0) == 1;

    std::map<std::string, double> saved;
    bool staged = false;
    st.profilesAvailable = false;
    if (s.hasProfiles()) {
        const auto list = parseObject(s.profileList());
        if (list) {
            st.profilesAvailable = true;
            if (list->HasKey(L"list")) {
                for (const auto& item : list->GetNamedArray(L"list")) {
                    if (item.ValueType() != JsonValueType::Object) continue;
                    const auto o = item.GetObject();
                    ProfileInfo p;
                    p.id = winrt::to_string(stringOr(o, L"id"));
                    p.title = px::displayTitle(p.id, stringOr(o, L"title"));
                    if (!p.id.empty()) st.profiles.push_back(std::move(p));
                }
            }
            st.currentId = s.profileCurrent().value_or(winrt::to_string(stringOr(*list, L"currentProfileId")));
            const auto def = parseObject(s.profileDetail(px::kDefaultProfileId));
            JsonObject config = def ? objectOr(*def, L"config") : JsonObject();
            if (st.currentId != px::kDefaultProfileId) {
                if (const auto cur = parseObject(s.profileDetail(st.currentId))) config = merged(config, objectOr(*cur, L"config"));
            } else if (const auto staging = parseObject(s.profileStaging(px::kDefaultProfileId))) {
                staged = staging->Size() > 0;
            }
            for (const auto& m : kManaged) {
                if (const auto v = numberIn(config, m.key)) saved[m.key] = *v;
            }
        }
    }
    // Modified: a shown setting differs from the active profile's saved value.
    for (const auto& [key, value] : saved) {
        if (key == px::kLocalDimming && !st.dimmingSupported) continue;
        if ((key == px::kCenterOn || key == px::kCenterLevel) && !st.centerSupported) continue;
        if (key == px::kSmartSmoothing && !st.aswAvailable) continue;
        const auto it = live.find(key);
        if (it != live.end() && !px::sameNumber(it->second, value)) {
            st.modified = true;
            break;
        }
    }
    st.modified = st.modified || staged;

    std::lock_guard lock(sh.mutex);
    st.busy = sh.state.busy;
    if (sh.edits != sh.jobGen) {
        // The user changed something after this read was queued; keep showing that.
        const QualityState& ui = sh.state;
        st.brightness = ui.brightness;
        st.dimming = ui.dimming;
        st.renderLevel = ui.renderLevel;
        st.renderRate = ui.renderRate;
        st.quadLevel = ui.quadLevel;
        st.centerLevel = ui.centerLevel;
        st.smartSmoothing = ui.smartSmoothing;
    }
    sh.state = std::move(st);
    sh.live = std::move(live);
    sh.saved = std::move(saved);
}

// EVO records changes made on its Default profile in a staging patch; mirror that.
void stageOnDefault(PiService& s, QualitySettings::Shared& sh, const std::map<std::string, double>& values) {
    {
        std::lock_guard lock(sh.mutex);
        if (!sh.state.profilesAvailable || !sh.state.currentIsDefault()) return;
    }
    JsonObject staging = parseObject(s.profileStaging(px::kDefaultProfileId)).value_or(JsonObject());
    for (const auto& [key, value] : values) staging.SetNamedValue(winrt::to_hstring(key), JsonValue::CreateNumberValue(value));
    if (!s.profileSetStaging(px::kDefaultProfileId, winrt::to_string(staging.Stringify()))) {
        LOG("pimax: updating the Default profile's staging failed");
    }
}

void writeGlobals(PiService& s, QualitySettings::Shared& sh, const std::map<std::string, double>& values) {
    backupPimaxConfig(sh);
    for (const auto& [key, value] : values) {
        const bool ok = writeNumber(s, key, managedScope(key), value);
        LOG("pimax: %s = %g%s", key.c_str(), value, ok ? "" : " FAILED");
    }
    stageOnDefault(s, sh, values);
    readAll(s, sh);
}

struct Support {
    bool dimming = false, center = true, asw = true, largeFov = false;
};

// Applies a profile the way EVO does: its config over the Default profile's (or Default plus its staging
// patch), only keys of EVO's profile items, typed like EVO, skipping refresh rate and recline, and
// skipping FOV when the profile was made for another headset.
bool applyProfile(PiService& s, const std::string& id, const Support& support) {
    const auto def = parseObject(s.profileDetail(px::kDefaultProfileId));
    const auto detail = id == px::kDefaultProfileId ? def : parseObject(s.profileDetail(id));
    if (!def || !detail) {
        LOG("pimax: can't read profile %s", id.c_str());
        return false;
    }
    JsonObject config = objectOr(*def, L"config");
    if (id != px::kDefaultProfileId) {
        config = merged(config, objectOr(*detail, L"config"));
    } else if (const auto staging = parseObject(s.profileStaging(px::kDefaultProfileId))) {
        config = merged(config, *staging);
    }
    const std::wstring headset = stringOr(objectOr(*def, L"baseInfo"), L"hmdDisplayName");
    const std::wstring made = stringOr(objectOr(*detail, L"baseInfo"), L"hmdDisplayName");
    const bool otherHeadset = !headset.empty() && !made.empty() && _wcsicmp(headset.c_str(), made.c_str()) != 0;
    if (otherHeadset) LOG("pimax: profile made for %ls, connected %ls: skipping FOV and refresh rate", made.c_str(), headset.c_str());

    std::vector<std::pair<std::string, IJsonValue>> entries;
    for (const auto& kv : config) entries.emplace_back(winrt::to_string(kv.Key()), kv.Value());
    std::stable_sort(entries.begin(), entries.end(),
                     [](const auto& a, const auto& b) { return px::applyOrder(a.first) < px::applyOrder(b.first); });
    int written = 0, failed = 0;
    for (const auto& [key, value] : entries) {
        if (!px::isProfileKey(key) || px::isSkippedOnApply(key)) continue;
        if (otherHeadset && px::isHeadsetSpecific(key)) continue;
        if (key == px::kLocalDimming && !support.dimming) continue;
        if ((key == px::kCenterOn || key == px::kCenterLevel) && !support.center) continue;
        if (key == px::kSmartSmoothing && !support.asw) continue;
        if (key == px::kLargeFov && !support.largeFov) continue;
        bool ok = false;
        switch (value.ValueType()) {
            case JsonValueType::Number: {
                const double n = value.GetNumber();
                const px::ValueKind kind = n == std::floor(n) ? px::ValueKind::Integer : px::ValueKind::Real;
                const px::Scope scope = px::scopeFor(key, kind);
                if (scope == px::Scope::String) {
                    ok = s.setString(key, std::to_string(n));
                } else if (scope == px::Scope::GlobalAppVector3) {
                    continue;
                } else {
                    ok = writeNumber(s, key, scope, n);
                }
                break;
            }
            case JsonValueType::String:
                ok = s.setString(key, winrt::to_string(value.GetString()));
                break;
            case JsonValueType::Array: {
                const auto a = value.GetArray();
                if (a.Size() != 3) continue;
                ok = s.setAppVector3(kGlobal, key, static_cast<float>(a.GetNumberAt(0)), static_cast<float>(a.GetNumberAt(1)),
                                     static_cast<float>(a.GetNumberAt(2)));
                break;
            }
            default: continue;
        }
        ++written;
        if (!ok) {
            ++failed;
            LOG("pimax: applying %s failed", key.c_str());
        }
    }
    LOG("pimax: applied profile %s: %d settings (%d failed)", id.c_str(), written, failed);
    return failed == 0;
}

Support supportOf(QualitySettings::Shared& sh, PiService& s) {
    Support sup;
    std::lock_guard lock(sh.mutex);
    sup.dimming = sh.state.dimmingSupported;
    sup.center = sh.state.centerSupported;
    sup.asw = sh.state.aswAvailable;
    sup.largeFov = s.getInt(px::kSupportLargeFov).value_or(0) == 1;
    return sup;
}

void setMessage(QualitySettings::Shared& sh, const std::wstring& text, bool error) {
    std::lock_guard lock(sh.mutex);
    sh.state.message = text;
    sh.state.messageError = error;
    sh.state.busy = false;
}

void setBusy(QualitySettings::Shared& sh) {
    std::lock_guard lock(sh.mutex);
    sh.state.busy = true;
    sh.state.message.clear();
}

void readGame(PiService& s, QualitySettings::Shared& sh, const std::string& gameId) {
    GameQuality g;
    g.gameId = std::wstring(gameId.begin(), gameId.end());
    g.loaded = g.valid = true;
    g.ownSettings = hasOwnConfig(gameId);
    const std::string& from = g.ownSettings ? gameId : std::string(kGlobal);
    g.renderLevel = s.getAppInt(from, px::kRenderLevel).value_or(-1);
    g.renderRate = s.getAppFloat(from, px::kRenderRate).value_or(1.0f);
    const int quadOn = s.getAppInt(from, px::kQuadViewsOn).value_or(0);
    const int quadLevel = s.getAppInt(from, px::kQuadViewsLevel).value_or(1);
    g.quadLevel = quadOn == 1 ? (quadLevel >= 0 ? quadLevel : 1) : -1;
    const int centerOn = s.getAppInt(from, px::kCenterOn).value_or(0);
    const int centerLevel = std::clamp(s.getAppInt(from, px::kCenterLevel).value_or(1), 0, 2);
    g.centerLevel = centerOn == 1 ? centerLevel : -1;
    g.smartSmoothing = s.getAppInt(from, px::kSmartSmoothing).value_or(0) == 1;
    g.halfRate = s.getAppInt(from, px::kFrameRateDivide).value_or(1) == 2;
    g.centerSupported = s.getInt(px::kSupportCenter).value_or(1) == 1;
    g.aswAvailable = s.getInt(px::kSmartSmoothingAvailable).value_or(1) == 1;
    std::lock_guard lock(sh.mutex);
    if (sh.game.gameId != g.gameId) return;  // the UI moved on to another game
    if (sh.edits != sh.jobGen && sh.game.loaded) {
        g.renderLevel = sh.game.renderLevel;
        g.renderRate = sh.game.renderRate;
        g.quadLevel = sh.game.quadLevel;
        g.centerLevel = sh.game.centerLevel;
        g.smartSmoothing = sh.game.smartSmoothing;
        g.halfRate = sh.game.halfRate;
    }
    sh.game = g;
}

// Per-game writes, typed like EVO's game settings page.
void writeGame(PiService& s, QualitySettings::Shared& sh, const std::string& gameId,
               const std::vector<std::pair<const char*, double>>& values) {
    backupPimaxConfig(sh);
    for (const auto& [key, value] : values) {
        const bool isFloat = std::string_view(key) == px::kRenderRate;
        const bool ok = isFloat ? s.setAppFloat(gameId, key, static_cast<float>(value))
                                : s.setAppInt(gameId, key, static_cast<int>(std::lround(value)));
        LOG("pimax: %s %s = %g%s", gameId.c_str(), key, value, ok ? "" : " FAILED");
    }
    readGame(s, sh, gameId);
}
}  // namespace

QualitySettings::QualitySettings(GameLibrary& service) : m_service(service), m_shared(std::make_shared<Shared>()) {}

void QualitySettings::post(std::function<void(PiService&, Shared&)> job, const std::string& coalesceKey) {
    uint64_t gen;
    {
        std::lock_guard lock(m_shared->mutex);
        gen = m_shared->edits;
    }
    m_service.post(
        [shared = m_shared, job = std::move(job), gen](PiService* s) {
            shared->jobGen = gen;
            if (!s) {
                std::lock_guard lock(shared->mutex);
                shared->state.loaded = true;
                shared->state.valid = false;
                shared->state.busy = false;
                return;
            }
            try {
                job(*s, *shared);
            } catch (const winrt::hresult_error& e) {
                LOG("pimax: error 0x%08lx %ls", static_cast<unsigned long>(e.code()), e.message().c_str());
                setMessage(*shared, L"Pimax's service returned something unexpected.", true);
            }
        },
        coalesceKey.empty() ? std::string() : "quality:" + coalesceKey);
}

void QualitySettings::postGame(std::function<void(PiService&, Shared&, const std::string&)> job, const std::string& coalesceKey) {
    std::wstring id;
    {
        std::lock_guard lock(m_shared->mutex);
        id = m_shared->game.gameId;
    }
    if (id.empty()) return;
    const std::string gameId = toUtf8(id);
    post([job = std::move(job), gameId](PiService& s, Shared& sh) { job(s, sh, gameId); },
         coalesceKey.empty() ? std::string() : "game:" + gameId + ":" + coalesceKey);
}

void QualitySettings::refresh() {
    post([](PiService& s, Shared& sh) { readAll(s, sh); }, "refresh");
}

QualityState QualitySettings::state() const {
    std::lock_guard lock(m_shared->mutex);
    return m_shared->state;
}

void QualitySettings::setBrightness(int value) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->state.brightness = value;
    }
    post([value](PiService& s, Shared& sh) { writeGlobals(s, sh, {{px::kBrightness, value}}); }, "brightness");
}

void QualitySettings::setLocalDimming(float value) {
    value = std::round(std::clamp(value, 0.0f, 1.0f) * 10) / 10;
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        if (m_shared->state.dimmingLocked) return;
        m_shared->state.dimming = value;
    }
    post([value](PiService& s, Shared& sh) { writeGlobals(s, sh, {{px::kLocalDimming, value}}); }, "dimming");
}

void QualitySettings::setRenderRate(float rate) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->state.renderRate = rate;
        m_shared->state.renderLevel = px::kRenderCustom;
    }
    // Same pair EVO writes for a custom render resolution.
    post([rate](PiService& s, Shared& sh) { writeGlobals(s, sh, {{px::kRenderRate, rate}, {px::kRenderLevel, px::kRenderCustom}}); },
         "render");
}

void QualitySettings::setQuadViews(int level) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        if (m_shared->state.quadBlocked && level >= 0) return;
        m_shared->state.quadLevel = level;
    }
    post([level](PiService& s, Shared& sh) {
        if (level < 0) {
            writeGlobals(s, sh, {{px::kQuadViewsOn, 0}, {px::kQuadViewsLevel, -1}});
        } else {
            writeGlobals(s, sh, {{px::kQuadViewsOn, 1}, {px::kQuadViewsLevel, level}});
        }
    }, "quad");
}

void QualitySettings::setCenterRendering(int level) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->state.centerLevel = level;
    }
    post([level](PiService& s, Shared& sh) {
        if (level < 0) {
            writeGlobals(s, sh, {{px::kCenterOn, 0}});
        } else {
            writeGlobals(s, sh, {{px::kCenterLevel, level}, {px::kCenterOn, 1}});
        }
    }, "center");
}

void QualitySettings::setSmartSmoothing(bool on) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->state.smartSmoothing = on;
    }
    post([on](PiService& s, Shared& sh) { writeGlobals(s, sh, {{px::kSmartSmoothing, on ? 1 : 0}}); }, "asw");
}

void QualitySettings::switchProfile(const std::string& id) {
    setBusy(*m_shared);
    post([id](PiService& s, Shared& sh) {
        backupPimaxConfig(sh);
        const bool ok = applyProfile(s, id, supportOf(sh, s));
        // EVO drops the Default profile's unsaved changes when another profile becomes active.
        if (id != px::kDefaultProfileId) s.profileSetStaging(px::kDefaultProfileId, "{}");
        const bool current = s.profileSetCurrent(id);
        LOG("pimax: active profile -> %s%s", id.c_str(), current ? "" : " FAILED");
        readAll(s, sh);
        const std::wstring title = sh.state.currentTitle();
        setMessage(sh, ok && current ? L"Switched to " + title + L"." : L"Some settings couldn't be applied; see the log.",
                   !(ok && current));
    });
}

void QualitySettings::saveProfile() {
    setBusy(*m_shared);
    post([](PiService& s, Shared& sh) {
        readAll(s, sh);
        std::string id;
        std::map<std::string, double> live;
        Support sup = supportOf(sh, s);
        {
            std::lock_guard lock(sh.mutex);
            id = sh.state.currentId;
            live = sh.live;
        }
        if (id.empty() || id == px::kDefaultProfileId) {
            setMessage(sh, L"Pimax EVO's Default profile can't be changed; save as a new profile.", true);
            return;
        }
        auto detail = parseObject(s.profileDetail(id));
        if (!detail) {
            setMessage(sh, L"Couldn't read the profile from Pimax's service.", true);
            return;
        }
        backupPimaxConfig(sh);
        JsonObject config = objectOr(*detail, L"config");
        for (const auto& [key, value] : live) {
            if (key == px::kLocalDimming && !sup.dimming) continue;
            if ((key == px::kCenterOn || key == px::kCenterLevel) && !sup.center) continue;
            if (key == px::kSmartSmoothing && !sup.asw) continue;
            const double v = isIntScope(managedScope(key)) ? std::round(value) : value;
            config.SetNamedValue(winrt::to_hstring(key), JsonValue::CreateNumberValue(v));
        }
        JsonObject base = objectOr(*detail, L"baseInfo");
        base.SetNamedValue(L"lastModified", JsonValue::CreateStringValue(isoNow()));
        detail->SetNamedValue(L"baseInfo", base);
        detail->SetNamedValue(L"config", config);
        const bool ok = s.profileSetDetail(id, winrt::to_string(detail->Stringify()));
        LOG("pimax: saved profile %s%s", id.c_str(), ok ? "" : " FAILED");
        readAll(s, sh);
        setMessage(sh, ok ? L"Saved." : L"Saving failed; see the log.", !ok);
    });
}

void QualitySettings::revertProfile() {
    setBusy(*m_shared);
    post([](PiService& s, Shared& sh) {
        std::string id;
        {
            std::lock_guard lock(sh.mutex);
            id = sh.state.currentId;
        }
        if (id.empty()) return setMessage(sh, {}, false);
        backupPimaxConfig(sh);
        if (id == px::kDefaultProfileId) s.profileSetStaging(px::kDefaultProfileId, "{}");
        const bool ok = applyProfile(s, id, supportOf(sh, s));
        readAll(s, sh);
        setMessage(sh, ok ? L"Back to the saved settings." : L"Some settings couldn't be applied; see the log.", !ok);
    });
}

void QualitySettings::createProfile(const std::wstring& rawName) {
    const std::wstring name = px::trimName(rawName);
    std::vector<std::wstring> titles;
    {
        std::lock_guard lock(m_shared->mutex);
        for (const auto& p : m_shared->state.profiles) titles.push_back(p.title);
    }
    const px::NameError err = px::validateProfileName(name, titles);
    if (err != px::NameError::None) {
        setMessage(*m_shared, px::nameErrorText(err), true);
        return;
    }
    setBusy(*m_shared);
    post([name](PiService& s, Shared& sh) {
        readAll(s, sh);
        std::string from;
        std::map<std::string, double> live;
        Support sup = supportOf(sh, s);
        {
            std::lock_guard lock(sh.mutex);
            from = sh.state.currentId.empty() ? px::kDefaultProfileId : sh.state.currentId;
            live = sh.live;
        }
        const auto def = parseObject(s.profileDetail(px::kDefaultProfileId));
        const auto base = from == px::kDefaultProfileId ? def : parseObject(s.profileDetail(from));
        if (!def || !base) {
            setMessage(sh, L"Couldn't read the current profile from Pimax's service.", true);
            return;
        }
        // The current working settings: the active profile over Default (plus Default's staging), then the
        // live values of what the overlay shows.
        JsonObject config = objectOr(*def, L"config");
        if (from != px::kDefaultProfileId) {
            config = merged(config, objectOr(*base, L"config"));
        } else if (const auto staging = parseObject(s.profileStaging(px::kDefaultProfileId))) {
            config = merged(config, *staging);
        }
        for (const auto& [key, value] : live) {
            if (key == px::kLocalDimming && !sup.dimming) continue;
            if ((key == px::kCenterOn || key == px::kCenterLevel) && !sup.center) continue;
            if (key == px::kSmartSmoothing && !sup.asw) continue;
            const double v = isIntScope(managedScope(key)) ? std::round(value) : value;
            config.SetNamedValue(winrt::to_hstring(key), JsonValue::CreateNumberValue(v));
        }
        const JsonObject baseInfo = objectOr(*base, L"baseInfo");
        const JsonObject defInfo = objectOr(*def, L"baseInfo");
        JsonObject info;
        info.SetNamedValue(L"title", JsonValue::CreateStringValue(name));
        info.SetNamedValue(L"description", JsonValue::CreateStringValue(L""));
        info.SetNamedValue(L"hmdDisplayName",
                           JsonValue::CreateStringValue(stringOr(baseInfo, L"hmdDisplayName", stringOr(defInfo, L"hmdDisplayName"))));
        info.SetNamedValue(L"opticalEngineType", JsonValue::CreateStringValue(stringOr(baseInfo, L"opticalEngineType")));
        info.SetNamedValue(L"lastModified", JsonValue::CreateStringValue(isoNow()));
        info.SetNamedValue(L"clientVersion", JsonValue::CreateStringValue(stringOr(baseInfo, L"clientVersion", L"2.0.0")));
        info.SetNamedValue(L"clientType", JsonValue::CreateStringValue(stringOr(baseInfo, L"clientType", L"r")));
        JsonObject detail;
        detail.SetNamedValue(L"baseInfo", info);
        detail.SetNamedValue(L"config", config);
        JsonObject state = objectOr(*base, L"evoProfileState");
        if (!state.HasKey(L"settings")) state.SetNamedValue(L"settings", JsonObject());
        detail.SetNamedValue(L"evoProfileState", state);

        backupPimaxConfig(sh);
        const auto id = s.profileCreate(winrt::to_string(detail.Stringify()));
        if (!id || id->empty()) {
            LOG("pimax: creating profile failed");
            readAll(s, sh);
            setMessage(sh, L"Creating the profile failed; see the log.", true);
            return;
        }
        if (from == px::kDefaultProfileId) s.profileSetStaging(px::kDefaultProfileId, "{}");
        const bool current = s.profileSetCurrent(*id);
        LOG("pimax: created profile %s \"%s\"%s", id->c_str(), toUtf8(name).c_str(), current ? "" : " (not made active)");
        readAll(s, sh);
        setMessage(sh, L"Created " + name + L".", false);
    });
}

void QualitySettings::deleteProfile(const std::string& id) {
    setBusy(*m_shared);
    post([id](PiService& s, Shared& sh) {
        std::wstring title;
        {
            std::lock_guard lock(sh.mutex);
            if (id == px::kDefaultProfileId || id == sh.state.currentId) {
                sh.state.busy = false;
                return;
            }
            for (const auto& p : sh.state.profiles) {
                if (p.id == id) title = p.title;
            }
        }
        backupPimaxConfig(sh);
        const bool ok = s.profileDelete(id);
        LOG("pimax: deleted profile %s%s", id.c_str(), ok ? "" : " FAILED");
        readAll(s, sh);
        setMessage(sh, ok ? L"Deleted " + title + L"." : L"Deleting the profile failed; see the log.", !ok);
    });
}

void QualitySettings::clearMessage() {
    std::lock_guard lock(m_shared->mutex);
    m_shared->state.message.clear();
    m_shared->state.messageError = false;
}

void QualitySettings::loadGame(const std::wstring& gameId) {
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->game = GameQuality{};
        m_shared->game.gameId = gameId;
    }
    postGame([](PiService& s, Shared& sh, const std::string& id) { readGame(s, sh, id); });
}

GameQuality QualitySettings::game() const {
    std::lock_guard lock(m_shared->mutex);
    return m_shared->game;
}

void QualitySettings::setGameRenderLevel(int level) {
    float rate = px::renderPresetRate(level);
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->game.renderLevel = level;
        if (rate > 0) m_shared->game.renderRate = rate;
    }
    postGame([level, rate](PiService& s, Shared& sh, const std::string& id) {
        if (rate > 0) {
            writeGame(s, sh, id, {{px::kRenderLevel, level}, {px::kRenderRate, rate}});
        } else {
            writeGame(s, sh, id, {{px::kRenderLevel, level}});
        }
    }, "render");
}

void QualitySettings::setGameRenderRate(float rate) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->game.renderLevel = px::kRenderCustom;
        m_shared->game.renderRate = rate;
    }
    postGame([rate](PiService& s, Shared& sh, const std::string& id) {
        writeGame(s, sh, id, {{px::kRenderLevel, px::kRenderCustom}, {px::kRenderRate, rate}});
    }, "render");
}

void QualitySettings::setGameQuadViews(int level) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->game.quadLevel = level;
        if (level >= 0) m_shared->game.centerLevel = -1;
    }
    // Per game, EVO makes Quad Views and Center Rendering exclusive and resets the FOV preset for Quad Views.
    postGame([level](PiService& s, Shared& sh, const std::string& id) {
        if (level < 0) {
            writeGame(s, sh, id, {{px::kQuadViewsOn, 0}, {px::kQuadViewsLevel, -1}});
        } else {
            writeGame(s, sh, id, {{px::kQuadViewsOn, 1}, {px::kQuadViewsLevel, level}, {px::kCenterOn, 0}, {px::kFovLevel, 0}});
        }
    }, "quad");
}

void QualitySettings::setGameCenterRendering(int level) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->game.centerLevel = level;
        if (level >= 0) m_shared->game.quadLevel = -1;
    }
    postGame([level](PiService& s, Shared& sh, const std::string& id) {
        if (level < 0) {
            writeGame(s, sh, id, {{px::kCenterOn, 0}});
        } else {
            writeGame(s, sh, id, {{px::kCenterOn, 1}, {px::kCenterLevel, level}, {px::kQuadViewsOn, 0}});
        }
    }, "center");
}

void QualitySettings::setGameSmartSmoothing(bool on) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->game.smartSmoothing = on;
    }
    postGame([on](PiService& s, Shared& sh, const std::string& id) { writeGame(s, sh, id, {{px::kSmartSmoothing, on ? 1 : 0}}); },
             "asw");
}

void QualitySettings::setGameHalfRate(bool on) {
    {
        std::lock_guard lock(m_shared->mutex);
        ++m_shared->edits;
        m_shared->game.halfRate = on;
    }
    postGame([on](PiService& s, Shared& sh, const std::string& id) { writeGame(s, sh, id, {{px::kFrameRateDivide, on ? 2 : 1}}); },
             "half");
}

void QualitySettings::resetGame() {
    // EVO's game settings "Reset" values for the settings shown here.
    postGame([](PiService& s, Shared& sh, const std::string& id) {
        std::vector<std::pair<const char*, double>> values{{px::kRenderLevel, -1}, {px::kRenderRate, 1},
                                                           {px::kQuadViewsOn, 1},  {px::kQuadViewsLevel, 1},
                                                           {px::kFovLevel, 0},     {px::kFrameRateDivide, 1}};
        GameQuality g;
        {
            std::lock_guard lock(sh.mutex);
            g = sh.game;
        }
        if (g.centerSupported) {
            values.push_back({px::kCenterOn, 0});
            values.push_back({px::kCenterLevel, 1});
        }
        if (g.aswAvailable) values.push_back({px::kSmartSmoothing, 0});
        writeGame(s, sh, id, values);
    });
}

}  // namespace pd
