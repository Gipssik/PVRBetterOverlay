#include "system/batteryreader.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <vector>

#include "log.h"

namespace pd::sys {

namespace {
constexpr auto kPollInterval = std::chrono::seconds(3);
constexpr long long kFirstRead = 512 * 1024;  // the end of the log at the start: the last block is in there
constexpr long long kMaxRead = 4 * 1024 * 1024;
constexpr size_t kKeepTail = 64 * 1024;       // enough for a block still being written
constexpr double kStaleSeconds = 120;          // Pimax Play writes at least every 30 s while it runs

double secondsSince(const FILETIME& ft) {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    const auto a = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    const auto b = (static_cast<unsigned long long>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    return b > a ? static_cast<double>(b - a) / 1e7 : 0;
}
}  // namespace

BatteryReader::~BatteryReader() { setActive(false); }

void BatteryReader::setActive(bool on) {
    if (on == m_thread.joinable()) return;
    if (on) {
        m_stop = false;
        m_thread = std::thread([this] { run(); });
        return;
    }
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    m_thread.join();
}

ControllerBatteries BatteryReader::latest() const {
    std::lock_guard lock(m_mutex);
    return m_latest;
}

void BatteryReader::run() {
    if (m_path.empty()) {
        wchar_t appData[MAX_PATH];
        if (!GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH)) return;
        m_path = std::wstring(appData) + L"\\PimaxClient\\logs\\main.log";
    }
    for (;;) {
        poll();
        std::unique_lock lock(m_mutex);
        if (m_wake.wait_for(lock, kPollInterval, [this] { return m_stop; })) break;
    }
}

void BatteryReader::poll() {
    ControllerBatteries result;
    // Pimax Play keeps writing and renames the file when it rotates it: share everything.
    HANDLE f = CreateFileW(m_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info{};
        if (GetFileInformationByHandle(f, &info)) {
            const unsigned long long id = (static_cast<unsigned long long>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
            const long long size = (static_cast<long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
            if (m_offset < 0) {
                m_offset = std::max(0LL, size - kFirstRead);  // first look: just the end
            } else if (id != m_fileId || size < m_offset) {
                m_offset = 0;  // rotated: a new file (the values known so far stay until it says otherwise)
                m_tail.clear();
            }
            m_fileId = id;
            const auto now = std::chrono::steady_clock::now();
            if (size != m_size) {
                if (m_size >= 0) m_grewAt = now;  // seen growing between two looks
                m_size = size;
            }
            const long long want = std::min(size - m_offset, kMaxRead);
            if (want > 0) {
                LARGE_INTEGER at;
                at.QuadPart = size - want;  // after a long pause, only the newest part
                std::vector<char> buf(static_cast<size_t>(want));
                DWORD got = 0;
                if (SetFilePointerEx(f, at, nullptr, FILE_BEGIN) && ReadFile(f, buf.data(), static_cast<DWORD>(want), &got, nullptr)) {
                    m_offset = at.QuadPart + got;
                    m_tail.append(buf.data(), got);
                    const ControllerBatteries b = lastControllerBatteries(m_tail);
                    if (b.found) {
                        if (b.hands[0].connected != m_known.hands[0].connected || b.hands[1].connected != m_known.hands[1].connected ||
                            !m_known.found) {
                            LOG("system: controllers from Pimax Play: left %s %d%%, right %s %d%%", b.hands[0].connected ? "on" : "off",
                                b.hands[0].percent, b.hands[1].connected ? "on" : "off", b.hands[1].percent);
                        }
                        m_known = b;
                    }
                    if (m_tail.size() > kKeepTail) m_tail.erase(0, m_tail.size() - kKeepTail);
                }
            }
            // Fresh while Pimax Play is still writing (by the file's time, or by it growing since we looked).
            const bool fresh = secondsSince(info.ftLastWriteTime) < kStaleSeconds ||
                               (m_grewAt && std::chrono::duration<double>(now - *m_grewAt).count() < kStaleSeconds);
            if (m_known.found && fresh) result = m_known;
        }
        CloseHandle(f);
    }
    std::lock_guard lock(m_mutex);
    m_latest = result;
}

}  // namespace pd::sys
