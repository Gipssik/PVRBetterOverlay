#include <cmath>
#include <cstdio>
#include <string>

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

static void demoIsComplete() {
    Snapshot s;
    makeDemo(100, s);
    CHECK(s.vr.fps > 0 && s.vr.refreshHz == 90);
    CHECK(s.vr.history.size() > 200 && s.vr.history.back().t <= 100);
    CHECK(s.gpu.load >= 0 && s.gpu.vramTotalGb > 0 && s.cpu.cores.size() == 16 && s.memory.totalGb > 0);
    CHECK(s.headset.loaded && s.session.headsetSeconds > 0);
}

int main() {
    parsesTheLastBlock();
    disconnectedAndCrlf();
    incompleteBlockIsSkipped();
    trackedCountsAsConnected();
    oddValues();
    demoIsComplete();
    if (g_failures == 0) std::printf("system_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
