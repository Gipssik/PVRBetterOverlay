#include "updater.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <cwchar>
#include <functional>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/base.h>

#include "log.h"
#include "updatecore.h"

namespace pd {

namespace {
constexpr double kFirstCheckDelay = 30;            // seconds after start
constexpr double kCheckInterval = 6 * 3600.0;
constexpr double kRetryInterval = 30 * 60.0;        // after a failed background check
constexpr uint64_t kMaxExeBytes = 64ull << 20;
constexpr int kMaxStartAttempts = 3;               // starts of a new version before rolling back
constexpr const wchar_t* kExeAsset = L"pi_overlay.exe";
constexpr const wchar_t* kShaAsset = L"pi_overlay.exe.sha256";
constexpr const wchar_t* kMarker = L"PVRBetterOverlay.release";
constexpr const wchar_t* kPending = L"update.pending.ini";
constexpr const wchar_t* kPendingSection = L"update";

std::wstring widen(const std::string& s) { return std::wstring(winrt::to_hstring(s)); }
std::string narrow(const std::wstring& s) { return winrt::to_string(s); }

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return s;
}

std::wstring dirOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

// Our exe's real path: Pimax's Runtime\pi_overlay.exe is usually a symlink to it.
std::wstring resolvedExePath() {
    wchar_t module[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    HANDLE h = CreateFileW(module, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return module;
    wchar_t final[MAX_PATH * 2] = {};
    const DWORD n = GetFinalPathNameByHandleW(h, final, static_cast<DWORD>(std::size(final)), FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n == 0 || n >= std::size(final)) return module;
    std::wstring path = final;
    if (path.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + path.substr(8);
    if (path.rfind(L"\\\\?\\", 0) == 0) return path.substr(4);
    return path;
}

std::wstring pimaxRuntimeDir() {
    wchar_t dir[MAX_PATH] = L"C:\\Program Files\\Pimax\\Runtime";
    DWORD size = sizeof dir;
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Pimax", L"RuntimePath", RRF_RT_REG_SZ, nullptr, dir, &size);
    std::wstring s = dir;
    while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}

std::wstring timestamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[32];
    swprintf(buf, 32, L"%04d%02d%02d%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return buf;
}

std::wstring clockNow() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[8];
    swprintf(buf, 8, L"%02d:%02d", t.wHour, t.wMinute);
    return buf;
}

// ProductName and FileVersion from an exe's version resource.
bool readProductInfo(const std::wstring& path, std::wstring& product, std::wstring& version) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (size == 0) return false;
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return false;
    auto query = [&](const wchar_t* key) {
        wchar_t* value = nullptr;
        UINT len = 0;
        const std::wstring sub = std::wstring(L"\\StringFileInfo\\040904b0\\") + key;
        if (!VerQueryValueW(data.data(), sub.c_str(), reinterpret_cast<void**>(&value), &len) || !value) return std::wstring();
        return std::wstring(value, wcsnlen(value, len));
    };
    product = query(L"ProductName");
    version = query(L"FileVersion");
    return true;
}

std::string sha256File(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::string hex;
    if (BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) &&
        BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0))) {
        std::vector<BYTE> buf(1 << 16);
        DWORD read = 0;
        bool ok = true;
        while (ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr) && read > 0) {
            if (!BCRYPT_SUCCESS(BCryptHashData(hash, buf.data(), read, 0))) {
                ok = false;
                break;
            }
        }
        BYTE digest[32];
        if (ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof digest, 0))) {
            static const char* kHex = "0123456789abcdef";
            for (const BYTE b : digest) {
                hex += kHex[b >> 4];
                hex += kHex[b & 15];
            }
        }
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(f);
    return hex;
}

struct WinHttpHandle {
    HINTERNET h = nullptr;
    ~WinHttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
};

struct HttpResult {
    bool ok = false;  // a response arrived and the body was read
    DWORD status = 0;
};

// GET over HTTPS, following redirects (release assets redirect to GitHub's CDN). The body goes into
// `body` or, when `file` is set, into that file.
HttpResult httpGet(const std::wstring& url, const wchar_t* accept, uint64_t limit, std::string* body, HANDLE file,
                   const std::function<void(uint64_t, uint64_t)>& progress, const std::atomic<bool>& cancel) {
    HttpResult result;
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    wchar_t host[256] = {}, path[2048] = {};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return result;

    const std::wstring agent = L"PVRBetterOverlay-updater/" + widen(PD_VERSION);
    WinHttpHandle session{WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h) {
        session.h = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session.h) return result;
    WinHttpSetTimeouts(session.h, 15000, 15000, 15000, 30000);
    WinHttpHandle connection{WinHttpConnect(session.h, host, parts.nPort, 0)};
    if (!connection.h) return result;
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request{WinHttpOpenRequest(connection.h, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
    if (!request.h) return result;
    if (accept) {
        const std::wstring header = std::wstring(L"Accept: ") + accept;
        WinHttpAddRequestHeaders(request.h, header.c_str(), static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
    }
    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        return result;
    }
    DWORD size = sizeof result.status;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &result.status, &size, WINHTTP_NO_HEADER_INDEX);
    DWORD total32 = 0;
    size = sizeof total32;
    uint64_t total = 0;
    if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &total32, &size, WINHTTP_NO_HEADER_INDEX)) {
        total = total32;
    }
    if (result.status != 200) {
        result.ok = true;  // a valid answer, just not a success
        return result;
    }
    if (total > limit) return result;

    std::vector<char> buf(1 << 16);
    uint64_t got = 0;
    for (;;) {
        if (cancel) return result;
        DWORD read = 0;
        if (!WinHttpReadData(request.h, buf.data(), static_cast<DWORD>(buf.size()), &read)) return result;
        if (read == 0) break;
        got += read;
        if (got > limit) return result;
        if (file) {
            DWORD written = 0;
            if (!WriteFile(file, buf.data(), read, &written, nullptr) || written != read) return result;
        } else if (body) {
            body->append(buf.data(), read);
        }
        if (progress) progress(got, total);
    }
    result.ok = true;
    return result;
}

std::wstring jsonString(const winrt::Windows::Data::Json::JsonObject& o, const wchar_t* name) {
    using winrt::Windows::Data::Json::JsonValueType;
    if (!o.HasKey(name)) return {};
    const auto v = o.GetNamedValue(name);
    return v.ValueType() == JsonValueType::String ? std::wstring(v.GetString()) : std::wstring();
}

std::wstring pendingPath(const std::wstring& dir) { return dir + L"\\" + kPending; }

void deleteMatching(const std::wstring& dir, const wchar_t* pattern, const std::wstring& keep) {
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((dir + L"\\" + pattern).c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (lower(fd.cFileName) == lower(keep)) continue;
        const std::wstring path = dir + L"\\" + fd.cFileName;
        // Still running (the version that just updated itself) can't be deleted; the next start retries.
        if (DeleteFileW(path.c_str())) LOG("update: removed %ls", fd.cFileName);
    } while (FindNextFileW(find, &fd));
    FindClose(find);
}
}  // namespace

Updater::Updater() {
    m_exePath = resolvedExePath();
    m_dir = dirOf(m_exePath);
    const bool inRuntime = lower(m_dir) == lower(pimaxRuntimeDir());
    if (!inRuntime && exists(m_dir + L"\\" + kMarker)) {
        m_canInstall = true;
    } else if (inRuntime) {
        m_installNote = L"Installed by an older install.cmd. Run install.cmd from the newest release once to update from the headset.";
    } else {
        m_installNote = L"Developer build in " + m_dir + L": update it with scripts\\deploy.ps1.";
    }
}

Updater::~Updater() {
    m_cancel = true;
    if (m_worker.joinable()) m_worker.join();
}

bool Updater::startup() {
    const std::wstring exe = resolvedExePath();
    const std::wstring dir = dirOf(exe);
    if (!exists(dir + L"\\" + kMarker)) return true;  // not a release install: nothing to manage

    const std::wstring pending = pendingPath(dir);
    wchar_t previous[MAX_PATH] = {}, to[64] = {};
    if (exists(pending)) {
        GetPrivateProfileStringW(kPendingSection, L"previous", L"", previous, MAX_PATH, pending.c_str());
        GetPrivateProfileStringW(kPendingSection, L"to", L"", to, 64, pending.c_str());
        const int attempts = static_cast<int>(GetPrivateProfileIntW(kPendingSection, L"attempts", 0, pending.c_str())) + 1;
        WritePrivateProfileStringW(kPendingSection, L"attempts", std::to_wstring(attempts).c_str(), pending.c_str());
        LOG("update: start %d of version %ls after an update", attempts, to);

        const std::wstring prevPath = dir + L"\\" + previous;
        if (attempts > kMaxStartAttempts && previous[0] && exists(prevPath)) {
            // The new version keeps failing before it settles: go back to the one that worked.
            const std::wstring failed = dir + L"\\pi_overlay.failed-" + to + L".exe";
            DeleteFileW(failed.c_str());
            if (MoveFileExW(exe.c_str(), failed.c_str(), 0)) {
                if (MoveFileExW(prevPath.c_str(), exe.c_str(), 0)) {
                    DeleteFileW(pending.c_str());
                    // Don't offer the broken version again ("Skip this version", as if the user had pressed it).
                    WritePrivateProfileStringW(L"PVRBetterOverlay", L"update_skipped", to,
                                               (appDataDir() + L"\\settings.ini").c_str());
                    LOG("update: version %ls failed to start %d times, rolled back to the previous version", to, attempts - 1);
                    return false;
                }
                MoveFileExW(failed.c_str(), exe.c_str(), 0);
            }
            LOG("update: rollback failed (error %lu)", GetLastError());
            DeleteFileW(pending.c_str());
        }
    }
    deleteMatching(dir, L"pi_overlay.old-*.exe", previous);
    deleteMatching(dir, L"pi_overlay.new.exe", {});
    deleteMatching(dir, L"pi_overlay.download", {});
    return true;
}

void Updater::confirmStartup() {
    if (!m_canInstall) return;
    deleteMatching(m_dir, L"pi_overlay.failed-*.exe", {});  // left by a rollback
    const std::wstring pending = pendingPath(m_dir);
    if (!exists(pending)) return;
    wchar_t previous[MAX_PATH] = {};
    GetPrivateProfileStringW(kPendingSection, L"previous", L"", previous, MAX_PATH, pending.c_str());
    DeleteFileW(pending.c_str());
    if (previous[0]) DeleteFileW((m_dir + L"\\" + previous).c_str());
    LOG("update: version %s runs fine, previous version removed", PD_VERSION);
}

void Updater::setState(UpdateStatus::State state, const std::wstring& error) {
    std::lock_guard lock(m_mutex);
    m_status.state = state;
    m_status.error = error;
}

UpdateStatus Updater::status() const {
    std::lock_guard lock(m_mutex);
    return m_status;
}

std::wstring Updater::releasePage() const { return L"https://github.com/" + widen(kRepo) + L"/releases/latest"; }

void Updater::startWorker(void (Updater::*job)()) {
    if (m_busy.exchange(true)) return;
    if (m_worker.joinable()) m_worker.join();
    m_worker = std::thread([this, job] {
        try {
            (this->*job)();
        } catch (const winrt::hresult_error& e) {
            LOG("update: error 0x%08lx", static_cast<unsigned long>(e.code()));
            setState(UpdateStatus::State::Error, L"Unexpected error");
        }
        m_busy = false;
    });
}

void Updater::tick(double now, bool autoCheck) {
    if (m_nextCheck < 0) m_nextCheck = now + kFirstCheckDelay;
    if (m_busy) return;
    if (status().state == UpdateStatus::State::Error && m_nextCheck - now > kRetryInterval) m_nextCheck = now + kRetryInterval;
    if (!autoCheck || now < m_nextCheck) return;
    m_nextCheck = now + kCheckInterval;
    const auto state = status().state;
    if (state == UpdateStatus::State::Downloading || state == UpdateStatus::State::Installing) return;
    startWorker(&Updater::doCheck);
}

void Updater::checkNow() {
    const auto state = status().state;
    if (state == UpdateStatus::State::Downloading || state == UpdateStatus::State::Installing) return;
    startWorker(&Updater::doCheck);
}

void Updater::install() {
    const UpdateStatus s = status();
    if (!m_canInstall || s.state != UpdateStatus::State::Available || !s.hasExeAsset) return;
    startWorker(&Updater::doInstall);
}

void Updater::doCheck() {
    using namespace winrt::Windows::Data::Json;
    const bool hadUpdate = status().state == UpdateStatus::State::Available;
    setState(UpdateStatus::State::Checking);

    std::string body;
    std::wstring url = L"https://api.github.com/repos/" + widen(kRepo) + L"/releases/latest";
    // For testing the updater against a local server: the checksum and version checks still apply.
    wchar_t overrideUrl[1024] = {};
    if (GetEnvironmentVariableW(L"PVRBETTEROVERLAY_UPDATE_URL", overrideUrl, 1024) > 0) url = overrideUrl;
    const HttpResult r = httpGet(url, L"application/vnd.github+json", 4 << 20, &body, nullptr, nullptr, m_cancel);
    auto fail = [&](const wchar_t* message) {
        LOG("update: check failed: %ls (http %lu)", message, r.status);
        // A failed background check doesn't take back an update that was already found.
        setState(hadUpdate ? UpdateStatus::State::Available : UpdateStatus::State::Error, hadUpdate ? L"" : message);
    };
    if (!r.ok) return fail(L"Could not reach GitHub");
    if (r.status == 403 || r.status == 429) return fail(L"GitHub is limiting update checks right now; try again later");
    if (r.status == 404) {
        LOG("update: no releases published");
        std::lock_guard lock(m_mutex);
        m_status.state = UpdateStatus::State::UpToDate;
        m_status.checkedAt = clockNow();
        return;
    }
    if (r.status != 200) return fail(L"GitHub answered with an error");

    JsonObject release{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(body), release)) return fail(L"Unexpected answer from GitHub");
    const std::wstring tag = jsonString(release, L"tag_name");
    const auto latest = parseVersion(narrow(tag));
    const auto current = parseVersion(PD_VERSION);
    if (!latest || !current) return fail(L"Unexpected version on GitHub");

    std::wstring exeUrl, shaUrl;
    if (release.HasKey(L"assets") && release.GetNamedValue(L"assets").ValueType() == JsonValueType::Array) {
        for (const auto& item : release.GetNamedArray(L"assets")) {
            if (item.ValueType() != JsonValueType::Object) continue;
            const auto asset = item.GetObject();
            const std::wstring name = jsonString(asset, L"name");
            if (lower(name) == lower(kExeAsset)) exeUrl = jsonString(asset, L"browser_download_url");
            if (lower(name) == lower(kShaAsset)) shaUrl = jsonString(asset, L"browser_download_url");
        }
    }

    std::lock_guard lock(m_mutex);
    m_status.checkedAt = clockNow();
    m_status.error.clear();
    if (*latest > *current) {
        m_status.state = UpdateStatus::State::Available;
        m_status.latest = toString(*latest);
        m_status.notes = releaseNoteLines(jsonString(release, L"body"), 200);
        m_status.hasExeAsset = !exeUrl.empty() && !shaUrl.empty();
        m_exeUrl = exeUrl;
        m_shaUrl = shaUrl;
        LOG("update: version %s available (running %s)%s", m_status.latest.c_str(), PD_VERSION,
            m_status.hasExeAsset ? "" : ", but the release has no pi_overlay.exe asset");
    } else {
        m_status.state = UpdateStatus::State::UpToDate;
        LOG("update: up to date (running %s, latest release %ls)", PD_VERSION, tag.c_str());
    }
}

void Updater::doInstall() {
    std::wstring exeUrl, shaUrl;
    std::string version;
    {
        std::lock_guard lock(m_mutex);
        exeUrl = m_exeUrl;
        shaUrl = m_shaUrl;
        version = m_status.latest;
        m_status.state = UpdateStatus::State::Downloading;
        m_status.progress = 0;
        m_status.error.clear();
    }
    auto fail = [&](const std::wstring& message) {
        LOG("update: install failed: %ls", message.c_str());
        std::lock_guard lock(m_mutex);
        // Back to "available" with the reason shown, so "Update now" can be tried again.
        m_status.state = UpdateStatus::State::Available;
        m_status.error = message;
    };

    // Never rename anything that isn't our own exe.
    std::wstring product, fileVersion;
    if (!readProductInfo(m_exePath, product, fileVersion) || product != L"PVRBetterOverlay") {
        return fail(L"The running exe isn't PVRBetterOverlay's; not replacing it");
    }

    std::string shaText;
    const HttpResult shaResult = httpGet(shaUrl, nullptr, 4096, &shaText, nullptr, nullptr, m_cancel);
    if (!shaResult.ok || shaResult.status != 200) return fail(L"Could not download the checksum");
    std::string expected = shaText.substr(0, shaText.find_first_of(" \t\r\n*"));
    std::transform(expected.begin(), expected.end(), expected.begin(), [](char c) { return static_cast<char>(tolower(c)); });
    if (expected.size() != 64) return fail(L"Invalid checksum file");

    const std::wstring download = m_dir + L"\\pi_overlay.download";
    HANDLE file = CreateFileW(download.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail(L"Cannot write to " + m_dir);
    const HttpResult exeResult = httpGet(exeUrl, nullptr, kMaxExeBytes, nullptr, file,
                                         [this](uint64_t got, uint64_t total) {
                                             if (total == 0) return;
                                             std::lock_guard lock(m_mutex);
                                             m_status.progress = static_cast<int>(got * 100 / total);
                                         },
                                         m_cancel);
    CloseHandle(file);
    if (!exeResult.ok || exeResult.status != 200) {
        DeleteFileW(download.c_str());
        return fail(m_cancel ? L"Cancelled" : L"Download failed");
    }

    const std::string actual = sha256File(download);
    if (actual != expected) {
        DeleteFileW(download.c_str());
        LOG("update: checksum mismatch: expected %s, got %s", expected.c_str(), actual.c_str());
        return fail(L"The download is damaged (checksum mismatch)");
    }
    const auto downloadedVersion = readProductInfo(download, product, fileVersion) ? parseVersion(narrow(fileVersion))
                                                                                  : std::nullopt;
    if (product != L"PVRBetterOverlay" || !downloadedVersion || toString(*downloadedVersion) != version) {
        DeleteFileW(download.c_str());
        return fail(L"The download isn't PVRBetterOverlay " + widen(version));
    }

    setState(UpdateStatus::State::Installing);
    const std::wstring staged = m_dir + L"\\pi_overlay.new.exe";
    const std::wstring oldName = L"pi_overlay.old-" + timestamp() + L".exe";
    const std::wstring old = m_dir + L"\\" + oldName;
    if (!MoveFileExW(download.c_str(), staged.c_str(), MOVEFILE_REPLACE_EXISTING)) return fail(L"Cannot stage the update");
    // A running exe can't be overwritten, but it can be renamed.
    if (!MoveFileExW(m_exePath.c_str(), old.c_str(), 0)) {
        DeleteFileW(staged.c_str());
        return fail(L"Cannot move the running version aside");
    }
    if (!MoveFileExW(staged.c_str(), m_exePath.c_str(), 0)) {
        MoveFileExW(old.c_str(), m_exePath.c_str(), 0);
        DeleteFileW(staged.c_str());
        return fail(L"Cannot put the new version in place");
    }
    const std::wstring pending = pendingPath(m_dir);
    WritePrivateProfileStringW(kPendingSection, L"from", widen(PD_VERSION).c_str(), pending.c_str());
    WritePrivateProfileStringW(kPendingSection, L"to", widen(version).c_str(), pending.c_str());
    WritePrivateProfileStringW(kPendingSection, L"previous", oldName.c_str(), pending.c_str());
    WritePrivateProfileStringW(kPendingSection, L"attempts", L"0", pending.c_str());
    LOG("update: installed %s (sha256 %s); restarting", version.c_str(), actual.c_str());
    m_restart = true;
}

int Updater::runCheck(bool install) {
    Updater updater;
    LOG("update check: exe %ls, can install %d%ls%ls", updater.m_exePath.c_str(), updater.m_canInstall,
        updater.m_installNote.empty() ? L"" : L" - ", updater.m_installNote.c_str());
    updater.doCheck();
    const UpdateStatus s = updater.status();
    LOG("update check: state %d latest '%s' exe asset %d error '%ls'", static_cast<int>(s.state), s.latest.c_str(),
        s.hasExeAsset, s.error.c_str());
    for (const auto& line : s.notes) LOG("  %ls", line.c_str());
    if (!install || s.state != UpdateStatus::State::Available) return s.state == UpdateStatus::State::Error ? 1 : 0;
    if (!updater.m_canInstall || !s.hasExeAsset) {
        LOG("update now: can't install here");
        return 1;
    }
    updater.doInstall();
    const UpdateStatus after = updater.status();
    LOG("update now: %ls", updater.m_restart ? L"installed; it runs from the next start of the overlay" : after.error.c_str());
    return updater.m_restart ? 0 : 1;
}

}  // namespace pd
