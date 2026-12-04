#pragma once

// Pimax's service client, PiPlayService.dll from Pimax's Runtime folder: the same exports Pimax Play and
// Pimax EVO call (EVO through FFI, see its main process). Only GameLibrary's worker thread uses it: the DLL
// keeps per-thread result buffers (PiService_GetThreadGlobalBuffer) and calls can block.
//
// Config scopes, as EVO names them:
//   int / float / string          PiService_Get/Set{Int,Float,String}Config(key)
//   globalApp{Int,Float,Vector3f} PiService_Get/SetApp*Config("global", key)  (Pimax's global defaults)
//   gameApp{Int,Float,Vector3f}   PiService_Get/SetApp*Config(gameId, key)    (per-game, applied at launch)
// A game without its own value reads back the global one.

#include <windows.h>

#include <array>
#include <optional>
#include <string>

namespace pd {

class PiService {
public:
    // Loads the DLL and connects to the service (retries a few times). Cheap once connected.
    bool connect();
    bool connected() const { return m_ready; }
    // EVO's profile API (PiService_Profile*); older Pimax Play services don't have it.
    bool hasProfiles() const { return m_profileGetList && m_profileGetCurrent && m_profileGetDetail && m_profileSetCurrent; }

    std::optional<int> getInt(const std::string& key);
    std::optional<float> getFloat(const std::string& key);
    std::optional<std::string> getString(const std::string& key);
    bool setInt(const std::string& key, int value);
    bool setFloat(const std::string& key, float value);
    bool setString(const std::string& key, const std::string& value);

    // appId "global" for Pimax's global defaults, or a game id.
    std::optional<int> getAppInt(const std::string& appId, const std::string& key);
    std::optional<float> getAppFloat(const std::string& appId, const std::string& key);
    bool setAppInt(const std::string& appId, const std::string& key, int value);
    bool setAppFloat(const std::string& appId, const std::string& key, float value);
    bool setAppVector3(const std::string& appId, const std::string& key, float x, float y, float z);
    std::optional<std::array<float, 3>> getAppVector3(const std::string& appId, const std::string& key);

    // Games.
    int getAppList(const char* params, char* buffer, int size);
    int startApp(const char* params);
    int refreshAppList();

    // Profiles (JSON text in, JSON text out). Empty optional = the call failed.
    std::optional<std::string> profileList();
    std::optional<std::string> profileCurrent();
    std::optional<std::string> profileDetail(const std::string& id);
    std::optional<std::string> profileStaging(const std::string& id);
    bool profileSetCurrent(const std::string& id);
    bool profileSetDetail(const std::string& id, const std::string& detail);
    bool profileSetStaging(const std::string& id, const std::string& detail);
    std::optional<std::string> profileCreate(const std::string& detail);  // the new profile's id
    bool profileDelete(const std::string& id);

private:
    template <typename T>
    void bind(T& fn, const char* name) {
        fn = reinterpret_cast<T>(GetProcAddress(m_dll, name));
    }
    std::optional<std::string> threadBuffer();

    HMODULE m_dll = nullptr;
    bool m_ready = false;

    int (*m_init)() = nullptr;
    int (*m_getAppList)(const char*, char*, int) = nullptr;
    int (*m_startApp)(const char*) = nullptr;
    int (*m_refreshAppList)() = nullptr;
    int (*m_getInt)(char*, int*) = nullptr;
    int (*m_setInt)(char*, int) = nullptr;
    int (*m_getFloat)(char*, float*) = nullptr;
    int (*m_setFloat)(char*, float) = nullptr;
    int (*m_getString)(const char*, char*, int) = nullptr;
    int (*m_setString)(const char*, const char*, int) = nullptr;
    int (*m_getAppInt)(const char*, char*, int*) = nullptr;
    int (*m_setAppInt)(const char*, char*, int) = nullptr;
    int (*m_getAppFloat)(const char*, char*, float*) = nullptr;
    int (*m_setAppFloat)(const char*, char*, float) = nullptr;
    int (*m_getAppVector3)(const char*, char*, float*, float*, float*) = nullptr;
    int (*m_setAppVector3)(const char*, char*, float, float, float) = nullptr;
    const char* (*m_threadBuffer)() = nullptr;
    int (*m_profileGetList)(int*) = nullptr;
    int (*m_profileGetCurrent)(char*, int) = nullptr;
    int (*m_profileGetDetail)(const char*, int*) = nullptr;
    int (*m_profileGetStaging)(const char*, int*) = nullptr;
    int (*m_profileSetCurrent)(const char*) = nullptr;
    int (*m_profileSetDetail)(const char*, const char*) = nullptr;
    int (*m_profileSetStaging)(const char*, const char*) = nullptr;
    int (*m_profileCreate)(const char*, char*, int) = nullptr;
    int (*m_profileDelete)(const char*) = nullptr;
};

}  // namespace pd
