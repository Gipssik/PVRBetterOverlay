#include "pimaxcapture.h"

#include <shlobj.h>
#include <tlhelp32.h>
#include <winternl.h>

#include <vector>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "log.h"

namespace pd {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

namespace {
std::wstring knownFolder(const KNOWNFOLDERID& id) {
    std::wstring dir;
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path))) dir = path;
    CoTaskMemFree(path);
    return dir;
}

std::wstring configPath() {
    const std::wstring roaming = knownFolder(FOLDERID_RoamingAppData);
    return roaming.empty() ? std::wstring() : roaming + L"\\PimaxClient\\config.json";
}

bool readFile(const std::wstring& path, std::string& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (16 << 20);
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = out.empty() || (ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) && read == out.size());
    }
    CloseHandle(f);
    return ok;
}

std::wstring stringValue(const JsonObject& o, const wchar_t* key) {
    if (!o.HasKey(key)) return {};
    const IJsonValue v = o.GetNamedValue(key);
    if (v.ValueType() == JsonValueType::String) return std::wstring(v.GetString());
    if (v.ValueType() == JsonValueType::Number) return std::to_wstring(static_cast<long long>(v.GetNumber()));
    return {};
}

std::optional<bool> boolValue(const JsonObject& o, const wchar_t* key) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::Boolean) return std::nullopt;
    return o.GetNamedBoolean(key);
}

std::optional<double> numberValue(const JsonObject& o, const wchar_t* key) {
    if (!o.HasKey(key)) return std::nullopt;
    const IJsonValue v = o.GetNamedValue(key);
    if (v.ValueType() == JsonValueType::Number) return v.GetNumber();
    if (v.ValueType() == JsonValueType::String) {
        try {
            return std::stod(std::wstring(v.GetString()));
        } catch (...) {
        }
    }
    return std::nullopt;
}

std::wstring trimmed(std::wstring s) {
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && iswspace(s[i])) ++i;
    return s.substr(i);
}

// The command line of another process (needs only PROCESS_QUERY_LIMITED_INFORMATION). Empty if unreadable.
std::wstring commandLineOf(DWORD pid) {
    using QueryFn = NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static const auto query =
        reinterpret_cast<QueryFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    if (!query) return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    constexpr ULONG kProcessCommandLineInformation = 60;
    std::vector<BYTE> buf(8192);
    ULONG needed = 0;
    NTSTATUS status = query(process, kProcessCommandLineInformation, buf.data(), static_cast<ULONG>(buf.size()), &needed);
    if (status < 0 && needed > buf.size() && needed < (1 << 20)) {
        buf.resize(needed);
        status = query(process, kProcessCommandLineInformation, buf.data(), static_cast<ULONG>(buf.size()), &needed);
    }
    CloseHandle(process);
    if (status < 0) return {};
    const auto* text = reinterpret_cast<const UNICODE_STRING*>(buf.data());
    if (!text->Buffer || text->Length == 0) return {};
    return std::wstring(text->Buffer, text->Length / sizeof(wchar_t));
}
}  // namespace

bool loadCaptureSettings(CaptureSettings& out) {
    out = CaptureSettings{};
    const std::wstring videos = knownFolder(FOLDERID_Videos);
    const std::wstring base = (videos.empty() ? std::wstring(L".") : videos) + L"\\PimaxEVO";
    out.recordDir = base + L"\\Recordings";
    out.screenshotDir = base + L"\\VRScreenshot";

    std::string text;
    const std::wstring path = configPath();
    if (path.empty() || !readFile(path, text)) return false;
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    JsonObject o{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(text), o)) {
        LOG("capture settings: can't parse %ls", path.c_str());
        return false;
    }
    if (auto v = normalizeResolution(stringValue(o, L"videoRes"))) out.resolution = *v;
    if (auto v = normalizeAspect(stringValue(o, L"videoAspect"))) out.aspect = *v;
    if (auto v = normalizeEye(stringValue(o, L"videoEyeMode"))) out.eye = *v;
    if (auto v = normalizeFps(stringValue(o, L"videoRecordFps"))) out.fps = *v;
    if (auto v = numberValue(o, L"videoRecordBitrate")) out.bitrateMbps = clampBitrate(*v);
    if (auto v = boolValue(o, L"videoIncludeMicAudio")) out.mic = *v;
    if (auto v = boolValue(o, L"videoRecordWatermark")) out.watermark = *v;
    if (auto v = normalizeEye(stringValue(o, L"screenshotViewport"))) out.screenshotEye = *v;
    out.screenshotFormat = stringValue(o, L"screenshotFormat") == L"jpg" ? L"jpg" : L"png";
    if (auto dir = trimmed(stringValue(o, L"evoRecordStoragePath")); !dir.empty()) out.recordDir = dir;
    if (auto dir = trimmed(stringValue(o, L"evoScreenshotStoragePath")); !dir.empty()) out.screenshotDir = dir;
    return true;
}

bool saveCaptureSetting(std::string_view key, const std::string& rawValue) {
    const std::wstring path = configPath();
    std::string text;
    if (path.empty() || !readFile(path, text)) return false;
    if (!setJsonValue(text, key, rawValue)) {
        LOG("capture settings: %ls isn't a JSON object; not writing it", path.c_str());
        return false;
    }
    // Like Play's own store: write a temporary file next to it, then replace the file in one step.
    const std::wstring temp = path + L".pvrbo.tmp";
    HANDLE f = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size() &&
                    FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        LOG("capture settings: writing %ls failed (error %lu)", path.c_str(), GetLastError());
        DeleteFileW(temp.c_str());
        return false;
    }
    LOG("capture settings: %.*s = %s", static_cast<int>(key.size()), key.data(), rawValue.c_str());
    return true;
}

bool ensureFolder(const std::wstring& path) {
    if (path.empty()) return false;
    const int r = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    if (r != ERROR_SUCCESS && r != ERROR_ALREADY_EXISTS && r != ERROR_FILE_EXISTS) {
        LOG("capture: can't create %ls (error %d)", path.c_str(), r);
    }
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

void CaptureWatch::start() {
    if (m_thread.joinable()) return;
    m_stop = false;
    m_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    m_thread = std::thread([this] { run(); });
}

void CaptureWatch::stop() {
    if (!m_thread.joinable()) return;
    m_stop = true;
    SetEvent(m_wake);
    m_thread.join();
    CloseHandle(m_wake);
    m_wake = nullptr;
    m_active = false;
}

void CaptureWatch::run() {
    bool unreadableLogged = false;
    while (!m_stop) {
        bool capturing = false;
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W entry{};
            entry.dwSize = sizeof entry;
            for (BOOL more = Process32FirstW(snapshot, &entry); more && !capturing; more = Process32NextW(snapshot, &entry)) {
                if (_wcsicmp(entry.szExeFile, L"PimaxToolkit.exe") != 0) continue;
                const std::wstring line = commandLineOf(entry.th32ProcessID);
                if (line.empty()) {
                    if (!unreadableLogged) LOG("capture watch: can't read PimaxToolkit's command line (pid %lu)", entry.th32ProcessID);
                    unreadableLogged = true;
                    continue;
                }
                capturing = isMirrorCaptureCommand(line);
            }
            CloseHandle(snapshot);
        }
        if (capturing != m_active) {
            LOG("capture watch: PimaxToolkit %s", capturing ? "is capturing the mirror" : "stopped capturing");
            m_active = capturing;
        }
        WaitForSingleObject(m_wake, 500);
    }
}

}  // namespace pd
