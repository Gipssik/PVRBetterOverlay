// Sample values for the System widgets: previews (--preview-widgets) and tests.

#include <cmath>

#include "system/sysdata.h"

namespace pd::sys {

void makeDemo(double now, Snapshot& out) {
    out = {};
    out.version = static_cast<uint64_t>(now * 10);

    // A game holding 90 Hz with a few dips, one of them deep enough for Smart Smoothing.
    out.vr.refreshHz = 90;
    out.vr.game = true;
    out.vr.smoothingAvailable = true;
    for (double t = now - 60; t <= now + 1e-6; t += 0.25) {
        const double phase = std::fmod(t + 600.0, 20.0);  // (preview times start near 0)
        float fps = 89.6f + 0.4f * static_cast<float>(std::sin(t * 3.1));
        if (phase > 6 && phase < 7.5) fps = 76.0f + 4.0f * static_cast<float>(std::sin(t * 5));
        if (phase > 14 && phase < 15) fps = 45.0f;
        out.vr.history.push_back({t, fps, phase > 14 && phase < 15});
    }
    out.vr.fps = out.vr.history.back().fps;
    out.vr.smoothing = out.vr.history.back().smoothing;
    out.vr.tone = fpsTone(out.vr.fps, out.vr.refreshHz);

    out.gpu.name = L"NVIDIA GeForce RTX 5080";
    out.gpu.load = 87;
    out.gpu.vramUsedGb = 11.4f;
    out.gpu.vramTotalGb = 16;
    out.gpu.tempC = 68;
    out.gpu.clockMhz = 2790;
    out.gpu.powerW = 286;
    out.gpu.powerLimitW = 360;
    out.gpu.fanPercent = 54;

    out.cpu.name = L"AMD Ryzen 7 9800X3D 8-Core Processor";
    out.cpu.clockMhz = 5200;
    out.cpu.tempC = 71;
    out.cpu.powerW = 94;
    out.power.totalW = out.cpu.powerW + out.gpu.powerW;
    out.power.peakW = 431;
    out.power.usedWh = 297;
    for (int i = 0; i < 16; ++i) {
        out.cpu.cores.push_back(static_cast<float>(i == 2 ? 92 : i == 5 ? 71 : 18 + (i * 37) % 40));
    }
    float sum = 0;
    for (const float c : out.cpu.cores) sum += c;
    out.cpu.load = sum / static_cast<float>(out.cpu.cores.size());

    out.memory.usedGb = 19.6f;
    out.memory.totalGb = 63.6f;
    out.memory.gameGb = 7.2f;
    out.memory.gameName = L"Le Mans Ultimate";

    out.headset.loaded = true;
    out.headset.model = L"Pimax Crystal Light";
    out.headset.refreshHz = 90;
    out.headset.profile = L"Le Mans Ultimate";
    out.headset.render = L"100%";
    out.headset.quadViews = L"Off";
    out.headset.centerRendering = L"Off";
    out.headset.smartSmoothingOn = true;

    out.session.headsetSeconds = 47 * 60 + 12;
    out.session.gameSeconds = 38 * 60 + 5;
    out.session.game = L"Le Mans Ultimate";
}

}  // namespace pd::sys
