#include "log.h"

#include <windows.h>
#include <shlobj.h>
#include <share.h>

#include <cstdarg>
#include <cstdio>
#include <locale.h>
#include <filesystem>
#include <mutex>

namespace pd {

namespace {
std::mutex g_mutex;
FILE* g_file = nullptr;
constexpr std::uintmax_t kMaxLogBytes = 4 * 1024 * 1024;
}  // namespace

std::wstring appDataDir() {
    std::wstring dir;
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &path))) {
        dir = path;
    }
    CoTaskMemFree(path);
    if (dir.empty()) {
        dir = L".";
    }
    // The project used to be called PimaxDesk: take its folder (settings, cover cache) along once.
    // If the move fails (e.g. a file is open), keep using the old folder rather than starting fresh.
    const std::wstring legacy = dir + L"\\PimaxDesk";
    dir += L"\\PVRBetterOverlay";
    if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(legacy.c_str()) != INVALID_FILE_ATTRIBUTES && !MoveFileW(legacy.c_str(), dir.c_str())) {
        return legacy;
    }
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void logInit(const std::wstring& dir) {
    std::lock_guard lock(g_mutex);
    const std::wstring path = dir + L"\\overlay.log";
    std::error_code ec;
    if (std::filesystem::exists(path, ec) && std::filesystem::file_size(path, ec) > kMaxLogBytes) {
        std::filesystem::rename(path, dir + L"\\overlay.prev.log", ec);
    }
    // Shared so diagnostic runs can log while the overlay is running; each line is flushed.
    g_file = _wfsopen(path.c_str(), L"a", _SH_DENYNO);
}

void logf(const char* fmt, ...) {
    char message[2048];
    va_list args;
    va_start(args, fmt);
    // %ls arguments (window titles, game names) as UTF-8: in the default "C" locale, a character outside ASCII
    // makes the conversion fail and the whole line would be lost.
    static const _locale_t utf8 = _create_locale(LC_ALL, ".UTF-8");
    if (utf8) {
        _vsnprintf_s_l(message, sizeof message, _TRUNCATE, fmt, utf8, args);
    } else {
        vsnprintf(message, sizeof message, fmt, args);
    }
    va_end(args);

    SYSTEMTIME t;
    GetLocalTime(&t);
    char line[2200];
    snprintf(line, sizeof line, "[%02d-%02d %02d:%02d:%02d.%03d] %s\n", t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
             t.wMilliseconds, message);
    OutputDebugStringA(line);

    std::lock_guard lock(g_mutex);
    if (g_file) {
        fputs(line, g_file);
        fflush(g_file);
    }
}

}  // namespace pd
