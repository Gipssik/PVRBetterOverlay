#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "system/cpusensors.h"
#include "system/pimaxplay.h"
#include "system/sysdata.h"

using namespace pd;
using namespace pd::sys;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

// A block as Pimax Play writes it (main.log), with its usual neighbours.
static std::string block(int status0, int battery0, int status1, int battery1, const char* eol = "\n") {
    std::string e = eol;
    auto line = [&](const std::string& s) { return "  " + s + "," + e; };
    return "[2026-11-27 20:13:04.716] [info]  [device-pump] HMDData Changed:  {" + e + line("isReady: 1") +
           line("HMD_hmdName: 'Pimax Crystal Light'") + line("HMD_control0_status: " + std::to_string(status0)) +
           line("HMD_control0_tracking_status: 0") + line("HMD_control0_battery_percent: " + std::to_string(battery0)) +
           line("HMD_control0_product_name: 'CRY-Controller L'") + line("HMD_control1_status: " + std::to_string(status1)) +
           line("HMD_control1_tracking_status: 0") + line("HMD_control1_battery_percent: " + std::to_string(battery1)) +
           "  runtime_uvc_error: 0" + e + "}" + e;
}

static void parsesTheLastBlock() {
    const std::string other = "[2026-11-27 20:12:50.519] [info]  [piplay-service] GetHMDInfo #5880: ret=0 isReady=1\n";
    const std::string log = other + block(1, 40, 0, 0) + other + block(2, 38, 1, 91) + other;
    const ControllerBatteries b = lastControllerBatteries(log);
    CHECK(b.found);
    CHECK(b.hands[0].connected && b.hands[0].percent == 38);
    CHECK(b.hands[1].connected && b.hands[1].percent == 91);
}

static void disconnectedAndCrlf() {
    const ControllerBatteries b = lastControllerBatteries(block(0, 0, 1, 7, "\r\n"));
    CHECK(b.found);
    CHECK(!b.hands[0].connected);
    CHECK(b.hands[1].connected && b.hands[1].percent == 7);
}

static void incompleteBlockIsSkipped() {
    // The newest block is still being written: the one before it counts.
    std::string partial = block(1, 10, 1, 10);
    partial.resize(partial.find("HMD_control1_status"));
    const ControllerBatteries b = lastControllerBatteries(block(1, 55, 0, 0) + partial);
    CHECK(b.found && b.hands[0].percent == 55 && !b.hands[1].connected);
    CHECK(!lastControllerBatteries(partial).found);
    CHECK(!lastControllerBatteries("").found);
    CHECK(!lastControllerBatteries("nothing to see here\n").found);
}

static void trackedCountsAsConnected() {
    // 2 (on and tracked) is what a controller in use reports nearly all the time.
    const ControllerBatteries b = lastControllerBatteries(block(0, 0, 2, 54));
    CHECK(!b.hands[0].connected && b.hands[1].connected && b.hands[1].percent == 54);
}

static void oddValues() {
    // Out of range or missing: unknown percent, still connected.
    std::string b = block(1, 140, 1, 0);
    const ControllerBatteries r = lastControllerBatteries(b);
    CHECK(r.hands[0].connected && r.hands[0].percent == -1);
    CHECK(r.hands[1].percent == 0);
}

template <typename T>
static void put(std::vector<char>& b, size_t at, T v) {
    std::memcpy(b.data() + at, &v, sizeof v);
}

static void afterburner() {
    constexpr size_t kHeader = 32, kEntry = 1324;
    std::vector<char> b(kHeader + 3 * kEntry + 100);
    put<uint32_t>(b, 0, 0x4D41484D);
    put<uint32_t>(b, 4, 0x20000);
    put<uint32_t>(b, 8, kHeader);
    put<uint32_t>(b, 12, 3);
    put<uint32_t>(b, 16, kEntry);
    const auto entry = [&](size_t i, const char* name, const char* units, float v) {
        std::memcpy(b.data() + kHeader + i * kEntry, name, std::strlen(name) + 1);
        std::memcpy(b.data() + kHeader + i * kEntry + 260, units, std::strlen(units) + 1);
        put(b, kHeader + i * kEntry + 1300, v);
    };
    entry(0, "CPU1 temperature", "\xB0""C", 90);
    entry(1, "CPU temperature", "\xB0""C", 71.5f);
    entry(2, "CPU power", "W", 94);
    CpuSensors s = parseAfterburner(b.data(), b.size());
    CHECK(s.tempC == 71.5f && s.powerW == 94);
    entry(1, "CPU temperature", "\xB0""C", FLT_MAX);  // no reading
    CHECK(parseAfterburner(b.data(), b.size()).tempC == -1);
    s = parseAfterburner(b.data(), kHeader + kEntry);  // cut short
    CHECK(s.tempC == -1 && s.powerW == -1);
    put<uint32_t>(b, 0, 0xDEAD);  // closed
    CHECK(parseAfterburner(b.data(), b.size()).powerW == -1);
    CHECK(parseAfterburner(nullptr, 0).tempC == -1);
}

static void coreTemp() {
    std::vector<char> b(8192);
    put<uint32_t>(b, 1536, 2);  // cores
    put<uint32_t>(b, 1540, 1);  // CPUs
    put(b, 1544, 64.0f);
    put(b, 1548, 72.0f);
    put<uint8_t>(b, 2687, 1);  // power supported
    put<uint32_t>(b, 2688, 2);
    put(b, 2692 + 512, 88.5f);
    CpuSensors s = parseCoreTemp(b.data(), b.size());
    CHECK(s.tempC == 72 && s.powerW == 88.5f);
    put<uint8_t>(b, 2685, 1);  // distance to TjMax
    put<uint32_t>(b, 1024, 95);
    CHECK(parseCoreTemp(b.data(), b.size()).tempC == 31);
    put<uint32_t>(b, 2688, 1);  // an older version has no power
    CHECK(parseCoreTemp(b.data(), b.size()).powerW == -1);
    CHECK(parseCoreTemp(b.data(), 100).tempC == -1);
}

static void libreHardwareMonitor() {
    const std::string json =
        R"J({"id":0,"Text":"Sensor","Value":"Value","Children":[{"id":1,"Text":"PC","Value":"","Children":[)J"
        R"J({"id":2,"Text":"AMD Ryzen 9 9950X3D","HardwareId":"/amdcpu/0","Children":[{"id":3,"Text":"Temperatures","Children":[)J"
        R"J({"id":4,"Text":"CCD1 (Tdie)","Value":"80,0 \u00B0C","SensorId":"/amdcpu/0/temperature/3","Type":"Temperature","Children":[]},)J"
        R"J({"id":5,"Text":"Core (Tctl/Tdie)","Min":"40,0 \u00B0C","Value":"71,4 \u00B0C","SensorId":"/amdcpu/0/temperature/2","Type":"Temperature","RawValue":71.4,"Children":[]}]},)J"
        R"J({"id":6,"Text":"Powers","Children":[{"id":7,"Text":"Package","Value":"94,2 W","SensorId":"/amdcpu/0/power/0","Type":"Power","Children":[]}]}]},)J"
        R"J({"id":8,"Text":"GPU","Children":[{"id":9,"Text":"CPU Package","Value":"300.0 W","SensorId":"/gpu-nvidia/0/power/0","Type":"Power","Children":[]}]}]}]})J";
    CpuSensors s = parseLibreHardwareMonitor(json);
    CHECK(std::fabs(s.tempC - 71.4f) < 0.01f && std::fabs(s.powerW - 94.2f) < 0.01f);
    s = parseLibreHardwareMonitor(R"J({"Text":"CPU Package","Value":"140.0 °F","SensorId":"/intelcpu/0/temperature/8","Type":"Temperature"})J");
    CHECK(std::fabs(s.tempC - 60) < 0.01f && s.powerW == -1);
    CHECK(parseLibreHardwareMonitor("").tempC == -1);
    CHECK(parseLibreHardwareMonitor("{\"Text\":\"x").tempC == -1);
}

static void demoIsComplete() {
    Snapshot s;
    makeDemo(100, s);
    CHECK(s.vr.fps > 0 && s.vr.refreshHz == 90);
    CHECK(s.vr.history.size() > 200 && s.vr.history.back().t <= 100);
    CHECK(s.gpu.load >= 0 && s.gpu.vramTotalGb > 0 && s.cpu.cores.size() == 16 && s.memory.totalGb > 0);
    CHECK(s.cpu.tempC > 0 && s.power.totalW == s.cpu.powerW + s.gpu.powerW && s.power.usedWh > 0);
    CHECK(s.headset.loaded && s.session.headsetSeconds > 0);
}

int main() {
    parsesTheLastBlock();
    disconnectedAndCrlf();
    incompleteBlockIsSkipped();
    trackedCountsAsConnected();
    oddValues();
    afterburner();
    coreTemp();
    libreHardwareMonitor();
    demoIsComplete();
    if (g_failures == 0) std::printf("system_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
