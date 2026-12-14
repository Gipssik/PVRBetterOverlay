#include "system/pimaxplay.h"

#include <cstdlib>
#include <string>

namespace pd::sys {

namespace {
// The integer after "<key>: " inside `block`, or `fallback`.
int field(std::string_view block, std::string_view key, int fallback) {
    std::string needle(key);
    needle += ':';
    const size_t at = block.find(needle);
    if (at == std::string_view::npos) return fallback;
    size_t i = at + needle.size();
    while (i < block.size() && block[i] == ' ') ++i;
    bool negative = false;
    if (i < block.size() && block[i] == '-') {
        negative = true;
        ++i;
    }
    if (i >= block.size() || block[i] < '0' || block[i] > '9') return fallback;
    int v = 0;
    while (i < block.size() && block[i] >= '0' && block[i] <= '9' && v < 100000) v = v * 10 + (block[i++] - '0');
    return negative ? -v : v;
}
}  // namespace

ControllerBatteries lastControllerBatteries(std::string_view text) {
    constexpr std::string_view kMarker = "HMDData Changed:";
    ControllerBatteries out;
    size_t end = text.size();
    while (end > 0) {
        const size_t at = text.rfind(kMarker, end - 1);
        if (at == std::string_view::npos) break;
        // The block runs to the first line that is just "}"; one still being written has none yet.
        const size_t open = text.find('{', at);
        const size_t close = open == std::string_view::npos ? open : text.find("\n}", open);
        if (open != std::string_view::npos && close != std::string_view::npos) {
            const std::string_view block = text.substr(open, close - open);
            for (int h = 0; h < 2; ++h) {
                const std::string prefix = "HMD_control" + std::to_string(h) + "_";
                const int status = field(block, prefix + "status", 0);
                const int percent = field(block, prefix + "battery_percent", -1);
                out.hands[h].connected = status > 0;
                out.hands[h].percent = percent >= 0 && percent <= 100 ? percent : -1;
            }
            out.found = true;
            return out;
        }
        end = at;
    }
    return out;
}

}  // namespace pd::sys
