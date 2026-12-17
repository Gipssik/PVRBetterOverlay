#include "system/hwmonitor.h"

#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <cwchar>
#include <map>
#include <memory>
#include <vector>

#include "log.h"
#include "system/cpusensors.h"

namespace pd::sys {

namespace {
constexpr double kGb = 1024.0 * 1024.0 * 1024.0;

// ---- NVML (loaded at run time from the NVIDIA driver) ----------------------------------------------------

struct NvmlDevice;
using NvmlHandle = NvmlDevice*;
struct NvmlUtilization {
    unsigned int gpu, memory;
};
struct NvmlMemory {
    unsigned long long total, free, used;
};
constexpr int kNvmlSuccess = 0;
constexpr int kNvmlTemperatureGpu = 0;
constexpr int kNvmlClockGraphics = 0;

class Nvml {
public:
    ~Nvml() {
        if (m_shutdown && m_ready) m_shutdown();
        if (m_lib) FreeLibrary(m_lib);
    }

    // Opens the device whose name matches the headset's adapter (or the only one).
    bool open(const std::wstring& adapterName) {
        m_lib = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m_lib) {
            wchar_t path[MAX_PATH];
            if (ExpandEnvironmentStringsW(L"%ProgramFiles%\\NVIDIA Corporation\\NVSMI\\nvml.dll", path, MAX_PATH)) {
                m_lib = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            }
        }
        if (!m_lib) return false;
        auto init = get<int (*)()>("nvmlInit_v2");
        m_shutdown = get<int (*)()>("nvmlShutdown");
        auto count = get<int (*)(unsigned*)>("nvmlDeviceGetCount_v2");
        auto byIndex = get<int (*)(unsigned, NvmlHandle*)>("nvmlDeviceGetHandleByIndex_v2");
        auto name = get<int (*)(NvmlHandle, char*, unsigned)>("nvmlDeviceGetName");
        m_util = get<int (*)(NvmlHandle, NvmlUtilization*)>("nvmlDeviceGetUtilizationRates");
        m_temp = get<int (*)(NvmlHandle, int, unsigned*)>("nvmlDeviceGetTemperature");
        m_clock = get<int (*)(NvmlHandle, int, unsigned*)>("nvmlDeviceGetClockInfo");
        m_power = get<int (*)(NvmlHandle, unsigned*)>("nvmlDeviceGetPowerUsage");
        m_limit = get<int (*)(NvmlHandle, unsigned*)>("nvmlDeviceGetEnforcedPowerLimit");
        m_fan = get<int (*)(NvmlHandle, unsigned*)>("nvmlDeviceGetFanSpeed");
        m_memory = get<int (*)(NvmlHandle, NvmlMemory*)>("nvmlDeviceGetMemoryInfo");
        if (!init || !count || !byIndex || !name || init() != kNvmlSuccess) return false;
        m_ready = true;
        unsigned n = 0;
        if (count(&n) != kNvmlSuccess || n == 0) return false;
        for (unsigned i = 0; i < n; ++i) {
            NvmlHandle h = nullptr;
            char buf[96] = {};
            if (byIndex(i, &h) != kNvmlSuccess || name(h, buf, sizeof buf) != kNvmlSuccess) continue;
            std::wstring wide(buf, buf + strlen(buf));
            if (!m_device || _wcsicmp(wide.c_str(), adapterName.c_str()) == 0) {
                m_device = h;
                m_name = wide;
            }
        }
        if (m_device) LOG("system: NVML for %ls", m_name.c_str());
        return m_device != nullptr;
    }

    void sample(GpuStats& g) const {
        g.name = m_name;
        NvmlUtilization u{};
        if (m_util && m_util(m_device, &u) == kNvmlSuccess) g.load = static_cast<float>(u.gpu);
        unsigned v = 0;
        if (m_temp && m_temp(m_device, kNvmlTemperatureGpu, &v) == kNvmlSuccess) g.tempC = static_cast<float>(v);
        if (m_clock && m_clock(m_device, kNvmlClockGraphics, &v) == kNvmlSuccess) g.clockMhz = static_cast<int>(v);
        if (m_power && m_power(m_device, &v) == kNvmlSuccess) g.powerW = v / 1000.0f;
        if (m_limit && m_limit(m_device, &v) == kNvmlSuccess) g.powerLimitW = v / 1000.0f;
        if (m_fan && m_fan(m_device, &v) == kNvmlSuccess) g.fanPercent = static_cast<int>(v);
        NvmlMemory m{};
        if (m_memory && m_memory(m_device, &m) == kNvmlSuccess && m.total > 0) {
            g.vramUsedGb = static_cast<float>(m.used / kGb);
            g.vramTotalGb = static_cast<float>(m.total / kGb);
        }
    }

private:
    template <typename F>
    F get(const char* name) {
        return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m_lib, name)));
    }

    HMODULE m_lib = nullptr;
    bool m_ready = false;
    NvmlHandle m_device = nullptr;
    std::wstring m_name;
    int (*m_shutdown)() = nullptr;
    int (*m_util)(NvmlHandle, NvmlUtilization*) = nullptr;
    int (*m_temp)(NvmlHandle, int, unsigned*) = nullptr;
    int (*m_clock)(NvmlHandle, int, unsigned*) = nullptr;
    int (*m_power)(NvmlHandle, unsigned*) = nullptr;
    int (*m_limit)(NvmlHandle, unsigned*) = nullptr;
    int (*m_fan)(NvmlHandle, unsigned*) = nullptr;
    int (*m_memory)(NvmlHandle, NvmlMemory*) = nullptr;
};

// ---- Performance counters ----------------------------------------------------------------------------------

class Counters {
public:
    ~Counters() {
        if (m_query) PdhCloseQuery(m_query);
    }

    bool open() {
        if (PdhOpenQueryW(nullptr, 0, &m_query) != ERROR_SUCCESS) return false;
        // "% Processor Utility" is what Task Manager shows (it counts boost clocks); "% Processor Time" on
        // systems without it.
        if (PdhAddEnglishCounterW(m_query, L"\\Processor Information(*)\\% Processor Utility", 0, &m_cores) != ERROR_SUCCESS) {
            m_cores = nullptr;
            PdhAddEnglishCounterW(m_query, L"\\Processor Information(*)\\% Processor Time", 0, &m_cores);
        }
        if (PdhAddEnglishCounterW(m_query, L"\\Processor Information(_Total)\\% Processor Performance", 0, &m_performance) !=
            ERROR_SUCCESS) {
            m_performance = nullptr;
        }
        if (PdhAddEnglishCounterW(m_query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &m_vram) != ERROR_SUCCESS) {
            m_vram = nullptr;
        }
        // The processor's own energy counters (RAPL), which Windows 11 publishes for everyone.
        if (PdhAddEnglishCounterW(m_query, L"\\Energy Meter(*)\\Power", 0, &m_energy) != ERROR_SUCCESS) m_energy = nullptr;
        PdhCollectQueryData(m_query);  // rates need two collections
        return true;
    }

    // `luid` picks the headset's adapter out of the GPU instances ("luid_0x00000000_0x0000D1A3_phys_0").
    void sample(CpuStats& cpu, float& vramUsedGb, int baseMhz, LUID luid) {
        if (!m_query || PdhCollectQueryData(m_query) != ERROR_SUCCESS) return;
        // Per logical processor: instances "<group>,<index>"; "_Total" and "<group>,_Total" are the sums.
        std::vector<std::pair<std::pair<int, int>, float>> cores;
        forEach(m_cores, [&](const wchar_t* name, double v) {
            int group = 0, index = 0;
            if (wcsstr(name, L"_Total")) {
                if (wcscmp(name, L"_Total") == 0) cpu.load = clampPercent(v);
                return;
            }
            if (swscanf_s(name, L"%d,%d", &group, &index) == 2) cores.push_back({{group, index}, clampPercent(v)});
        });
        std::sort(cores.begin(), cores.end());
        cpu.cores.clear();
        for (const auto& c : cores) cpu.cores.push_back(c.second);
        if (m_performance && baseMhz > 0) {
            PDH_FMT_COUNTERVALUE value{};
            if (PdhGetFormattedCounterValue(m_performance, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &value) == ERROR_SUCCESS &&
                value.CStatus == ERROR_SUCCESS) {
                cpu.clockMhz = static_cast<int>(value.doubleValue * baseMhz / 100.0 + 0.5);
            }
        }
        // One instance per package, "RAPL_Package0_PKG" (others are parts of it: cores, graphics), in milliwatts.
        double milliwatts = 0;
        forEach(m_energy, [&](const wchar_t* name, double v) {
            const size_t n = wcslen(name);
            if (n > 8 && _wcsnicmp(name, L"RAPL", 4) == 0 && _wcsicmp(name + n - 4, L"_PKG") == 0) milliwatts += v;
        });
        if (milliwatts > 100 && milliwatts < 2e6) cpu.powerW = static_cast<float>(milliwatts / 1000);
        wchar_t prefix[64];
        swprintf(prefix, 64, L"luid_0x%08X_0x%08X", static_cast<unsigned>(luid.HighPart), static_cast<unsigned>(luid.LowPart));
        double bytes = 0;
        bool found = false;
        forEach(m_vram, [&](const wchar_t* name, double v) {
            if (_wcsnicmp(name, prefix, wcslen(prefix)) == 0) {
                bytes += v;
                found = true;
            }
        });
        if (found) vramUsedGb = static_cast<float>(bytes / kGb);
    }

private:
    static float clampPercent(double v) { return static_cast<float>(std::clamp(v, 0.0, 100.0)); }

    template <typename F>
    void forEach(PDH_HCOUNTER counter, F&& f) {
        if (!counter) return;
        DWORD size = 0, count = 0;
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, nullptr) != PDH_MORE_DATA) {
            return;
        }
        m_buffer.resize(size + sizeof(PDH_FMT_COUNTERVALUE_ITEM_W));
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(m_buffer.data());
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, items) != ERROR_SUCCESS) return;
        for (DWORD i = 0; i < count; ++i) {
            if (items[i].FmtValue.CStatus == ERROR_SUCCESS || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA) {
                f(items[i].szName, items[i].FmtValue.doubleValue);
            }
        }
    }

    PDH_HQUERY m_query = nullptr;
    PDH_HCOUNTER m_cores = nullptr, m_performance = nullptr, m_vram = nullptr, m_energy = nullptr;
    std::vector<uint8_t> m_buffer;
};

// ---- Monitoring programs ---------------------------------------------------------------------------------

// Copies another program's shared memory; empty if it isn't there.
std::vector<uint8_t> copyMapping(const wchar_t* name) {
    std::vector<uint8_t> out;
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (!mapping) mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, (std::wstring(L"Global\\") + name).c_str());
    if (!mapping) return out;
    if (const void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) {
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(view, &info, sizeof info)) {
            const auto* bytes = static_cast<const uint8_t*>(view);
            out.assign(bytes, bytes + std::min<SIZE_T>(info.RegionSize, 4 * 1024 * 1024));
        }
        UnmapViewOfFile(view);
    }
    CloseHandle(mapping);
    return out;
}

// Libre Hardware Monitor's web server on this PC.
class LibreHardwareMonitor {
public:
    ~LibreHardwareMonitor() {
        if (m_connection) WinHttpCloseHandle(m_connection);
        if (m_session) WinHttpCloseHandle(m_session);
    }

    CpuSensors read() {
        // Not there: look again now and then. (Windows takes a while to refuse a connection, hence the short timeouts.)
        const auto now = std::chrono::steady_clock::now();
        if (now < m_next) return {};
        const std::string json = get();
        if (json.empty()) m_next = now + std::chrono::seconds(20);
        return parseLibreHardwareMonitor(json);
    }

private:
    std::string get() {
        if (!m_session) {
            m_session = WinHttpOpen(L"PVRBetterOverlay", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (!m_session) return {};
            WinHttpSetTimeouts(m_session, 300, 300, 500, 500);
            m_connection = WinHttpConnect(m_session, L"127.0.0.1", static_cast<INTERNET_PORT>(kLibreHardwareMonitorPort), 0);
        }
        if (!m_connection) return {};
        HINTERNET request = WinHttpOpenRequest(m_connection, L"GET", L"/data.json", nullptr, WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
        if (!request) return {};
        std::string body;
        DWORD status = 0, size = sizeof status;
        if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(request, nullptr) &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                                &size, WINHTTP_NO_HEADER_INDEX) &&
            status == 200) {
            for (DWORD available = 0; WinHttpQueryDataAvailable(request, &available) && available > 0;) {
                const size_t at = body.size();
                if (at + available > 8 * 1024 * 1024) break;
                body.resize(at + available);
                DWORD read = 0;
                const bool ok = WinHttpReadData(request, body.data() + at, available, &read) != 0;
                body.resize(at + (ok ? read : 0));
                if (!ok || read == 0) break;
            }
        }
        WinHttpCloseHandle(request);
        return body;
    }

    HINTERNET m_session = nullptr, m_connection = nullptr;
    std::chrono::steady_clock::time_point m_next{};
};

// Fills in what Windows itself doesn't tell. Returns where the temperature came from.
const char* readCpuSensors(CpuStats& cpu, LibreHardwareMonitor& libre) {
    const char* source = "none";
    const auto take = [&](const CpuSensors& s, const char* name) {
        if (cpu.tempC < 0 && s.tempC >= 0) {
            cpu.tempC = s.tempC;
            source = name;
        }
        if (cpu.powerW < 0) cpu.powerW = s.powerW;
    };
    const auto mapped = [](const wchar_t* name, CpuSensors (*parse)(const void*, size_t)) {
        const auto bytes = copyMapping(name);
        return parse(bytes.data(), bytes.size());
    };
    take(mapped(kAfterburnerMapping, parseAfterburner), "MSI Afterburner");
    if (cpu.tempC < 0 || cpu.powerW < 0) take(mapped(kCoreTempMapping, parseCoreTemp), "Core Temp");
    if (cpu.tempC < 0) take(libre.read(), "Libre Hardware Monitor");
    return source;
}

std::wstring registryString(const wchar_t* key, const wchar_t* value) {
    wchar_t buf[256] = {};
    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
    std::wstring s = buf;
    while (!s.empty() && s.back() == L' ') s.pop_back();
    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    return s;
}

int registryDword(const wchar_t* key, const wchar_t* value) {
    DWORD v = 0, size = sizeof v;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS) return -1;
    return static_cast<int>(v);
}
}  // namespace

HardwareMonitor::~HardwareMonitor() { setActive(false); }

void HardwareMonitor::setAdapter(LUID luid, const std::wstring& name, uint64_t dedicatedBytes, uint32_t vendorId) {
    std::lock_guard lock(m_mutex);
    m_luid = luid;
    m_adapterName = name;
    m_dedicated = dedicatedBytes;
    m_vendor = vendorId;
}

void HardwareMonitor::setActive(bool on) {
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

void HardwareMonitor::setGame(uint32_t pid, const std::wstring& name) {
    std::lock_guard lock(m_mutex);
    m_gamePid = pid;
    m_gameName = name;
}

void HardwareMonitor::setRuntimeGpuLoad(float percent) {
    std::lock_guard lock(m_mutex);
    m_runtimeGpuLoad = percent;
}

HardwareMonitor::Result HardwareMonitor::latest() const {
    std::lock_guard lock(m_mutex);
    return m_result;
}

void HardwareMonitor::run() {
    LUID luid;
    std::wstring adapterName;
    uint64_t dedicated;
    uint32_t vendor;
    {
        std::lock_guard lock(m_mutex);
        luid = m_luid;
        adapterName = m_adapterName;
        dedicated = m_dedicated;
        vendor = m_vendor;
    }
    const wchar_t* kCpuKey = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
    const std::wstring cpuName = registryString(kCpuKey, L"ProcessorNameString");
    const int baseMhz = registryDword(kCpuKey, L"~MHz");

    Counters counters;
    const bool countersOk = counters.open();
    auto nvml = std::make_unique<Nvml>();
    if (vendor != 0x10DE || !nvml->open(adapterName)) nvml.reset();
    LOG("system: hardware sampling on (counters %d, NVML %d, GPU %ls)", countersOk, nvml != nullptr, adapterName.c_str());

    LibreHardwareMonitor libre;
    std::string cpuSource;

    for (;;) {
        uint32_t gamePid;
        std::wstring gameName;
        float runtimeGpu;
        {
            std::unique_lock lock(m_mutex);
            if (m_wake.wait_for(lock, std::chrono::seconds(1), [this] { return m_stop; })) break;
            gamePid = m_gamePid;
            gameName = m_gameName;
            runtimeGpu = m_runtimeGpuLoad;
        }

        Result r;
        r.cpu.name = cpuName;
        r.gpu.name = adapterName;
        float pdhVram = -1;
        counters.sample(r.cpu, pdhVram, baseMhz, luid);
        const bool windowsPower = r.cpu.powerW >= 0;
        const std::string source = std::string("temperature from ") + readCpuSensors(r.cpu, libre) + ", power from " +
                                   (windowsPower ? "Windows" : r.cpu.powerW >= 0 ? "a monitoring program" : "none");
        if (source != cpuSource) {
            cpuSource = source;
            LOG("system: CPU %s", source.c_str());
        }

        MEMORYSTATUSEX ms{sizeof ms};
        if (GlobalMemoryStatusEx(&ms)) {
            r.memory.totalGb = static_cast<float>(ms.ullTotalPhys / kGb);
            r.memory.usedGb = static_cast<float>((ms.ullTotalPhys - ms.ullAvailPhys) / kGb);
        }
        if (gamePid) {
            r.memory.gameName = gameName;
            HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, gamePid);
            if (!p) p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, gamePid);
            if (p) {
                PROCESS_MEMORY_COUNTERS_EX pmc{};
                pmc.cb = sizeof pmc;
                if (GetProcessMemoryInfo(p, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc)) {
                    r.memory.gameGb = static_cast<float>(pmc.PrivateUsage / kGb);
                }
                CloseHandle(p);
            }
        }

        if (nvml) nvml->sample(r.gpu);
        if (r.gpu.load < 0 && runtimeGpu >= 0) r.gpu.load = runtimeGpu;
        if (r.gpu.vramUsedGb < 0 && pdhVram >= 0) r.gpu.vramUsedGb = pdhVram;
        if (r.gpu.vramTotalGb < 0 && dedicated > 0) r.gpu.vramTotalGb = static_cast<float>(dedicated / kGb);

        std::lock_guard lock(m_mutex);
        r.version = m_result.version + 1;
        m_result = std::move(r);
    }
    LOG("system: hardware sampling off");
}

}  // namespace pd::sys
