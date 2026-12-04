#include "piservice.h"

#include <array>
#include <vector>

#include "log.h"

namespace pd {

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

// The DLL's getters and setters take a mutable key buffer.
struct KeyBuffer {
    explicit KeyBuffer(const std::string& key) : data(key.begin(), key.end()) { data.push_back('\0'); }
    char* get() { return data.data(); }
    std::vector<char> data;
};
}  // namespace

bool PiService::connect() {
    if (m_ready) return true;
    if (!m_dll) {
        const std::wstring path = pimaxRuntimeDir() + L"\\PiPlayService.dll";
        // Altered search path: its dependencies live next to it in Pimax's Runtime folder.
        m_dll = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!m_dll) {
            LOG("pimax: cannot load %ls (error %lu)", path.c_str(), GetLastError());
            return false;
        }
        bind(m_init, "PiServiceInit");
        bind(m_getAppList, "PiService_GetAppList");
        bind(m_startApp, "PiService_StartApp");
        bind(m_refreshAppList, "PiService_RefreshAppList");
        bind(m_getInt, "PiService_GetIntConfig");
        bind(m_setInt, "PiService_SetIntConfig");
        bind(m_getFloat, "PiService_GetFloatConfig");
        bind(m_setFloat, "PiService_SetFloatConfig");
        bind(m_getString, "PiService_GetStringConfig");
        bind(m_setString, "PiService_SetStringConfig");
        bind(m_getAppInt, "PiService_GetAppIntConfig");
        bind(m_setAppInt, "PiService_SetAppIntConfig");
        bind(m_getAppFloat, "PiService_GetAppFloatConfig");
        bind(m_setAppFloat, "PiService_SetAppFloatConfig");
        bind(m_getAppVector3, "PiService_GetAppVector3FloatConfig");
        bind(m_setAppVector3, "PiService_SetAppVector3FloatConfig");
        bind(m_threadBuffer, "PiService_GetThreadGlobalBuffer");
        bind(m_profileGetList, "PiService_ProfileGetList");
        bind(m_profileGetCurrent, "PiService_ProfileGetCurrent");
        bind(m_profileGetDetail, "PiService_ProfileGetDetail");
        bind(m_profileGetStaging, "PiService_ProfileGetStaging");
        bind(m_profileSetCurrent, "PiService_ProfileSetCurrent");
        bind(m_profileSetDetail, "PiService_ProfileSetDetail");
        bind(m_profileSetStaging, "PiService_ProfileSetStaging");
        bind(m_profileCreate, "PiService_ProfileCreate");
        bind(m_profileDelete, "PiService_ProfileDelete");
        if (!m_init || !m_getAppList || !m_startApp) {
            LOG("pimax: PiPlayService.dll is missing expected exports");
            return false;
        }
        if (!m_threadBuffer) {
            m_profileGetList = nullptr;  // profile results come through the thread buffer
        }
        LOG("pimax: service DLL loaded; profiles %s", hasProfiles() ? "available (Pimax EVO)" : "not available");
    }
    // Pimax Play retries this too; the service may still be starting.
    for (int attempt = 1; attempt <= 5; ++attempt) {
        const int r = m_init();
        if (r == 0) {
            m_ready = true;
            LOG("pimax: service connected");
            return true;
        }
        LOG("pimax: PiServiceInit -> %d (attempt %d)", r, attempt);
        Sleep(500);
    }
    return false;
}

std::optional<int> PiService::getInt(const std::string& key) {
    int v = 0;
    KeyBuffer k(key);
    if (!m_getInt || m_getInt(k.get(), &v) != 0) return std::nullopt;
    return v;
}

std::optional<float> PiService::getFloat(const std::string& key) {
    float v = 0;
    KeyBuffer k(key);
    if (!m_getFloat || m_getFloat(k.get(), &v) != 0) return std::nullopt;
    return v;
}

std::optional<std::string> PiService::getString(const std::string& key) {
    if (!m_getString) return std::nullopt;
    std::vector<char> buf(1024, '\0');
    if (m_getString(key.c_str(), buf.data(), static_cast<int>(buf.size()) - 1) != 0) return std::nullopt;
    return std::string(buf.data());
}

bool PiService::setInt(const std::string& key, int value) {
    KeyBuffer k(key);
    return m_setInt && m_setInt(k.get(), value) == 0;
}

bool PiService::setFloat(const std::string& key, float value) {
    KeyBuffer k(key);
    return m_setFloat && m_setFloat(k.get(), value) == 0;
}

bool PiService::setString(const std::string& key, const std::string& value) {
    return m_setString && m_setString(key.c_str(), value.c_str(), static_cast<int>(value.size())) == 0;
}

std::optional<int> PiService::getAppInt(const std::string& appId, const std::string& key) {
    int v = 0;
    KeyBuffer k(key);
    if (!m_getAppInt || m_getAppInt(appId.c_str(), k.get(), &v) != 0) return std::nullopt;
    return v;
}

std::optional<float> PiService::getAppFloat(const std::string& appId, const std::string& key) {
    float v = 0;
    KeyBuffer k(key);
    if (!m_getAppFloat || m_getAppFloat(appId.c_str(), k.get(), &v) != 0) return std::nullopt;
    return v;
}

bool PiService::setAppInt(const std::string& appId, const std::string& key, int value) {
    KeyBuffer k(key);
    return m_setAppInt && m_setAppInt(appId.c_str(), k.get(), value) == 0;
}

bool PiService::setAppFloat(const std::string& appId, const std::string& key, float value) {
    KeyBuffer k(key);
    return m_setAppFloat && m_setAppFloat(appId.c_str(), k.get(), value) == 0;
}

bool PiService::setAppVector3(const std::string& appId, const std::string& key, float x, float y, float z) {
    KeyBuffer k(key);
    return m_setAppVector3 && m_setAppVector3(appId.c_str(), k.get(), x, y, z) == 0;
}

std::optional<std::array<float, 3>> PiService::getAppVector3(const std::string& appId, const std::string& key) {
    std::array<float, 3> v{};
    KeyBuffer k(key);
    if (!m_getAppVector3 || m_getAppVector3(appId.c_str(), k.get(), &v[0], &v[1], &v[2]) != 0) return std::nullopt;
    return v;
}

int PiService::getAppList(const char* params, char* buffer, int size) { return m_getAppList(params, buffer, size); }
int PiService::startApp(const char* params) { return m_startApp(params); }
int PiService::refreshAppList() { return m_refreshAppList ? m_refreshAppList() : -1; }

std::optional<std::string> PiService::threadBuffer() {
    const char* text = m_threadBuffer ? m_threadBuffer() : nullptr;
    if (!text) return std::nullopt;
    return std::string(text);
}

std::optional<std::string> PiService::profileList() {
    int size = 0;
    if (!m_profileGetList || m_profileGetList(&size) != 0) return std::nullopt;
    return threadBuffer();
}

std::optional<std::string> PiService::profileCurrent() {
    char id[256] = {};
    if (!m_profileGetCurrent || m_profileGetCurrent(id, sizeof id - 1) != 0) return std::nullopt;
    return std::string(id);
}

std::optional<std::string> PiService::profileDetail(const std::string& id) {
    int size = 0;
    if (!m_profileGetDetail || m_profileGetDetail(id.c_str(), &size) != 0) return std::nullopt;
    return threadBuffer();
}

std::optional<std::string> PiService::profileStaging(const std::string& id) {
    int size = 0;
    if (!m_profileGetStaging || m_profileGetStaging(id.c_str(), &size) != 0) return std::nullopt;
    return threadBuffer();
}

bool PiService::profileSetCurrent(const std::string& id) {
    return m_profileSetCurrent && m_profileSetCurrent(id.c_str()) == 0;
}

bool PiService::profileSetDetail(const std::string& id, const std::string& detail) {
    return m_profileSetDetail && m_profileSetDetail(id.c_str(), detail.c_str()) == 0;
}

bool PiService::profileSetStaging(const std::string& id, const std::string& detail) {
    return m_profileSetStaging && m_profileSetStaging(id.c_str(), detail.c_str()) == 0;
}

std::optional<std::string> PiService::profileCreate(const std::string& detail) {
    char id[256] = {};
    if (!m_profileCreate || m_profileCreate(detail.c_str(), id, sizeof id - 1) != 0) return std::nullopt;
    return std::string(id);
}

bool PiService::profileDelete(const std::string& id) { return m_profileDelete && m_profileDelete(id.c_str()) == 0; }

}  // namespace pd
