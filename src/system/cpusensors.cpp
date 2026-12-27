#include "system/cpusensors.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace pd::sys {

namespace {
float plausibleTemp(float c) { return std::isfinite(c) && c > 0 && c < 130 ? c : -1.0f; }
float plausiblePower(float w) { return std::isfinite(w) && w > 0 && w < 2000 ? w : -1.0f; }
float fromFahrenheit(float f) { return (f - 32) * 5 / 9; }

struct AfterburnerHeader {
    uint32_t signature;  // 'MAHM'; 0xDEAD once Afterburner has closed
    uint32_t version, headerSize, entries, entrySize;
};
// The start of an entry: names and units are fixed 260 byte fields.
constexpr size_t kAfterburnerText = 260;
constexpr size_t kAfterburnerData = 5 * kAfterburnerText;  // name, units, both localized, format

struct CoreTempData {
    uint32_t load[256];
    uint32_t tjMax[128];
    uint32_t coreCount, cpuCount;
    float temp[256];
    float vid, cpuSpeed, fsbSpeed, multiplier;
    char cpuName[100];
    uint8_t fahrenheit, deltaToTjMax;
    // From version 2 on.
    uint8_t tdpSupported, powerSupported;
    uint32_t structVersion;
    uint32_t tdp[128];
    float power[128];
    float multipliers[256];
};
static_assert(offsetof(CoreTempData, structVersion) == 2688 && sizeof(CoreTempData) == 4740);

// The text of `"key":"..."` in a JSON object without nested objects.
std::string_view field(std::string_view object, std::string_view key) {
    const std::string quoted = "\"" + std::string(key) + "\"";
    size_t at = object.find(quoted);
    if (at == std::string_view::npos) return {};
    at = object.find_first_not_of(" \t\r\n:", at + quoted.size());
    if (at == std::string_view::npos || object[at] != '"') return {};
    const size_t end = object.find('"', at + 1);
    return end == std::string_view::npos ? std::string_view{} : object.substr(at + 1, end - at - 1);
}

// "57.3 °C", "57,3 °C", "135.1 °F", "88.0 W"
float number(std::string_view text, bool& fahrenheit) {
    fahrenheit = !text.empty() && text.back() == 'F';
    float value = 0, scale = 1;
    bool digits = false, fraction = false;
    for (const char c : text) {
        if (c >= '0' && c <= '9') {
            digits = true;
            value = value * 10 + static_cast<float>(c - '0');
            if (fraction) scale *= 10;
        } else if ((c == '.' || c == ',') && digits && !fraction) {
            fraction = true;
        } else {
            break;
        }
    }
    return digits ? value / scale : -1.0f;
}
}  // namespace

CpuSensors parseAfterburner(const void* data, size_t size) {
    CpuSensors out;
    AfterburnerHeader h{};
    if (!data || size < sizeof h) return out;
    std::memcpy(&h, data, sizeof h);
    if (h.signature != 0x4D41484D || h.headerSize < sizeof h || h.entrySize < kAfterburnerData + sizeof(float)) return out;
    const char* bytes = static_cast<const char*>(data);
    for (uint32_t i = 0; i < std::min<uint32_t>(h.entries, 1024); ++i) {
        const size_t at = h.headerSize + static_cast<size_t>(i) * h.entrySize;
        if (at + h.entrySize > size) break;
        const auto text = [&](size_t offset) {
            const char* s = bytes + at + offset;
            return std::string_view(s, static_cast<size_t>(std::find(s, s + kAfterburnerText, '\0') - s));
        };
        const std::string_view name = text(0), units = text(kAfterburnerText);
        float value;
        std::memcpy(&value, bytes + at + kAfterburnerData, sizeof value);  // FLT_MAX = no reading
        if (name == "CPU temperature") {
            out.tempC = plausibleTemp(!units.empty() && units.back() == 'F' ? fromFahrenheit(value) : value);
        } else if (name == "CPU power") {
            out.powerW = plausiblePower(value);
        }
    }
    return out;
}

CpuSensors parseCoreTemp(const void* data, size_t size) {
    CpuSensors out;
    if (!data || size < sizeof(CoreTempData)) return out;
    CoreTempData d;
    std::memcpy(&d, data, sizeof d);
    const uint32_t cpus = std::clamp<uint32_t>(d.cpuCount, 1, 128);
    const uint32_t cores = std::min<uint32_t>(d.coreCount, 256);  // of each CPU
    for (uint32_t i = 0; i < std::min<uint32_t>(cores * cpus, 256); ++i) {
        float t = d.temp[i];
        if (d.deltaToTjMax) t = static_cast<float>(d.tjMax[i / cores]) - t;
        else if (d.fahrenheit) t = fromFahrenheit(t);
        out.tempC = std::max(out.tempC, plausibleTemp(t));  // the hottest core
    }
    if (d.structVersion >= 2 && d.powerSupported && cores > 0) {
        float sum = 0;
        for (uint32_t i = 0; i < cpus; ++i) sum += std::max(0.0f, plausiblePower(d.power[i]));
        out.powerW = plausiblePower(sum);
    }
    return out;
}

CpuSensors parseLibreHardwareMonitor(std::string_view json) {
    // A tree of objects; sensors are its leaves, so each one is the text between two braces.
    CpuSensors out;
    int bestTemp = 99;
    for (size_t open = json.find('{'); open != std::string_view::npos;) {
        const size_t next = json.find_first_of("{}", open + 1);
        if (next == std::string_view::npos) break;
        if (json[next] == '}') {
            const std::string_view sensor = json.substr(open, next - open);
            const std::string_view id = field(sensor, "SensorId");
            if (id.starts_with("/amdcpu/") || id.starts_with("/intelcpu/")) {
                const std::string_view type = field(sensor, "Type"), name = field(sensor, "Text");
                bool fahrenheit = false;
                const float value = number(field(sensor, "Value"), fahrenheit);
                if (type == "Temperature") {
                    // Which one is "the" CPU temperature, best first.
                    const std::string_view names[] = {"Core (Tctl/Tdie)", "Core (Tdie)", "CPU Package", "Core (Tctl)", "Core Max"};
                    const int rank = static_cast<int>(std::find(std::begin(names), std::end(names), name) - std::begin(names));
                    const float t = plausibleTemp(fahrenheit ? fromFahrenheit(value) : value);
                    if (rank < 5 && rank < bestTemp && t > 0) {
                        bestTemp = rank;
                        out.tempC = t;
                    }
                } else if (type == "Power" && (name == "Package" || name == "CPU Package")) {
                    out.powerW = plausiblePower(value);
                }
            }
        }
        open = json.find('{', next);
    }
    return out;
}

}  // namespace pd::sys
