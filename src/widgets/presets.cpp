#include "widgets/presets.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <fstream>
#include <optional>
#include <sstream>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace pd::widgets {

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

namespace {
constexpr int kFormat = 2;  // 2: one plugin per preset, the themes by density

const wchar_t* styleKey(Style s) {
    switch (s) {
        case Style::Detailed: return L"detailed";
        case Style::Large: return L"large";
        case Style::Minimal: return L"minimal";
        default: return L"standard";
    }
}
std::optional<Style> knownStyle(const std::wstring& k) {
    for (int i = 0; i < kStyleCount; ++i) {
        if (k == styleKey(static_cast<Style>(i))) return static_cast<Style>(i);
    }
    return std::nullopt;
}
Style styleFromKey(const std::wstring& k) { return knownStyle(k).value_or(Style::Standard); }
// The looks from before the themes went by density, onto the theme that kept their look.
Style styleFromLegacyKey(const std::wstring& k, bool& transparent) {
    transparent = k == L"float";
    if (k == L"broadcast") return Style::Detailed;
    if (k == L"instrument" || k == L"hologram") return Style::Large;
    return Style::Standard;  // minimal, float, glass
}

std::wstring str(const JsonObject& o, const wchar_t* key, const std::wstring& fallback = L"") {
    if (!o.HasKey(key)) return fallback;
    const auto v = o.GetNamedValue(key);
    return v.ValueType() == JsonValueType::String ? std::wstring(v.GetString()) : fallback;
}
double num(const JsonObject& o, const wchar_t* key, double fallback) {
    if (!o.HasKey(key)) return fallback;
    const auto v = o.GetNamedValue(key);
    return v.ValueType() == JsonValueType::Number ? v.GetNumber() : fallback;
}
bool boolean(const JsonObject& o, const wchar_t* key, bool fallback) {
    if (!o.HasKey(key)) return fallback;
    const auto v = o.GetNamedValue(key);
    return v.ValueType() == JsonValueType::Boolean ? v.GetBoolean() : fallback;
}
JsonArray numbers(std::initializer_list<float> values) {
    JsonArray a;
    for (const float v : values) a.Append(JsonValue::CreateNumberValue(v));
    return a;
}
bool readNumbers(const JsonObject& o, const wchar_t* key, float* out, int count) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::Array) return false;
    const auto a = o.GetNamedArray(key);
    if (static_cast<int>(a.Size()) != count) return false;
    for (int i = 0; i < count; ++i) {
        const auto v = a.GetAt(i);
        if (v.ValueType() != JsonValueType::Number) return false;
        out[i] = static_cast<float>(v.GetNumber());
        if (!std::isfinite(out[i])) return false;
    }
    return true;
}
std::optional<JsonObject> parse(const std::string& json) {
    if (json.empty()) return std::nullopt;
    JsonObject o{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(json), o)) return std::nullopt;
    return o;
}
}  // namespace

std::string toUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring fromUtf8(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string readTextFile(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);  // BOM from editors
    return text;
}

bool writeTextFile(const std::wstring& path, const std::string& text) {
    const std::wstring tmp = path + L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text;
        if (!out) return false;
    }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::wstring presetFileName(const std::wstring& name) {
    std::wstring out;
    for (const wchar_t c : name) {
        out.push_back(c < 0x20 || wcschr(L"\\/:*?\"<>|", c) ? L'_' : c);
    }
    while (!out.empty() && (out.back() == L'.' || out.back() == L' ')) out.pop_back();
    if (out.empty()) out = L"preset";
    return out + L".json";
}

std::string presetToJson(const Preset& p) {
    JsonObject o;
    o.SetNamedValue(L"format", JsonValue::CreateNumberValue(kFormat));
    o.SetNamedValue(L"name", JsonValue::CreateStringValue(p.name));
    o.SetNamedValue(L"style", JsonValue::CreateStringValue(styleKey(p.style)));
    o.SetNamedValue(L"transparent", JsonValue::CreateBooleanValue(p.transparent));
    o.SetNamedValue(L"gazeDim", JsonValue::CreateBooleanValue(p.gazeDim));
    o.SetNamedValue(L"game", JsonValue::CreateStringValue(p.game));
    // In-place positions are relative to the recentered pose (where you looked when you last held Home).
    o.SetNamedValue(L"positions", JsonValue::CreateStringValue(L"recentered"));
    JsonObject widgets;
    for (const auto& [key, w] : p.widgets) {
        JsonObject j;
        j.SetNamedValue(L"enabled", JsonValue::CreateBooleanValue(w.enabled));
        j.SetNamedValue(L"anchor", JsonValue::CreateStringValue(w.anchor == Anchor::Head   ? L"head"
                                                                      : w.anchor == Anchor::Game ? L"game"
                                                                                                 : L"world"));
        if (w.placed) {
            j.SetNamedValue(L"position", numbers({w.pose.position.x, w.pose.position.y, w.pose.position.z}));
            j.SetNamedValue(L"orientation",
                            numbers({w.pose.orientation.x, w.pose.orientation.y, w.pose.orientation.z, w.pose.orientation.w}));
        }
        if (w.widthM > 0) j.SetNamedValue(L"width", JsonValue::CreateNumberValue(w.widthM));
        j.SetNamedValue(L"opacity", JsonValue::CreateNumberValue(kOpacities[std::clamp(w.opacity, 0, kOpacityCount - 1)]));
        j.SetNamedValue(L"locked", JsonValue::CreateBooleanValue(w.locked));
        if (w.style) j.SetNamedValue(L"style", JsonValue::CreateStringValue(styleKey(*w.style)));
        JsonObject options;
        for (const auto& [k, v] : w.options) options.SetNamedValue(winrt::to_hstring(k), JsonValue::CreateNumberValue(v));
        j.SetNamedValue(L"options", options);
        widgets.SetNamedValue(winrt::to_hstring(key), j);
    }
    o.SetNamedValue(L"widgets", widgets);
    JsonObject settings;
    for (const auto& [k, v] : p.settings) settings.SetNamedValue(winrt::to_hstring(k), JsonValue::CreateNumberValue(v));
    o.SetNamedValue(L"settings", settings);
    return winrt::to_string(o.Stringify());
}

bool presetFromJson(const std::string& json, Preset& p) {
    const auto parsed = parse(json);
    if (!parsed) return false;
    const JsonObject& o = *parsed;
    p = Preset{};
    p.name = str(o, L"name");
    if (num(o, L"format", 1) >= kFormat) {
        p.style = styleFromKey(str(o, L"style"));
        p.transparent = boolean(o, L"transparent", false);
    } else {
        p.style = styleFromLegacyKey(str(o, L"style"), p.transparent);
    }
    p.gazeDim = boolean(o, L"gazeDim", false);
    p.game = str(o, L"game");
    // Earlier presets kept in-place positions in raw tracking space, which moves between runs: those widgets
    // go back to their default spots (relative to the recentered pose), keeping their size.
    const bool recentered = str(o, L"positions") == L"recentered";
    if (o.HasKey(L"widgets") && o.GetNamedValue(L"widgets").ValueType() == JsonValueType::Object) {
        for (const auto& kv : o.GetNamedObject(L"widgets")) {
            if (kv.Value().ValueType() != JsonValueType::Object) continue;
            const JsonObject j = kv.Value().GetObject();
            Placement w;
            w.enabled = boolean(j, L"enabled", false);
            const std::wstring anchor = str(j, L"anchor");
            w.anchor = anchor == L"head" ? Anchor::Head : anchor == L"game" ? Anchor::Game : Anchor::World;
            float pos[3], rot[4];
            if (readNumbers(j, L"position", pos, 3) && readNumbers(j, L"orientation", rot, 4)) {
                const float len = std::sqrt(rot[0] * rot[0] + rot[1] * rot[1] + rot[2] * rot[2] + rot[3] * rot[3]);
                if (len > 1e-3f) {
                    w.pose.position = {pos[0], pos[1], pos[2]};
                    w.pose.orientation = {rot[0] / len, rot[1] / len, rot[2] / len, rot[3] / len};
                    w.placed = recentered || w.anchor != Anchor::World;
                }
            }
            if (j.HasKey(L"width") && j.GetNamedValue(L"width").ValueType() == JsonValueType::Number) {
                w.widthM = std::clamp(static_cast<float>(num(j, L"width", 0)), 0.05f, 2.0f);
            }
            const double opacity = num(j, L"opacity", 1.0);
            w.opacity = 0;
            for (int i = 0; i < kOpacityCount; ++i) {
                if (std::fabs(opacity - kOpacities[i]) < std::fabs(opacity - kOpacities[w.opacity])) w.opacity = i;
            }
            w.locked = boolean(j, L"locked", false);
            w.style = knownStyle(str(j, L"style"));
            if (j.HasKey(L"options") && j.GetNamedValue(L"options").ValueType() == JsonValueType::Object) {
                for (const auto& opt : j.GetNamedObject(L"options")) {
                    if (opt.Value().ValueType() == JsonValueType::Number) {
                        w.options[winrt::to_string(opt.Key())] = static_cast<int>(opt.Value().GetNumber());
                    }
                }
            }
            p.widgets[winrt::to_string(kv.Key())] = std::move(w);
        }
    }
    if (o.HasKey(L"settings") && o.GetNamedValue(L"settings").ValueType() == JsonValueType::Object) {
        for (const auto& kv : o.GetNamedObject(L"settings")) {
            if (kv.Value().ValueType() == JsonValueType::Number) {
                p.settings[winrt::to_string(kv.Key())] = static_cast<int>(kv.Value().GetNumber());
            }
        }
    }
    return true;
}

std::map<std::string, Preset> splitLegacyPreset(const Preset& p) {
    std::map<std::string, Preset> out;
    for (const auto& [key, w] : p.widgets) {
        const size_t slash = key.find('/');
        if (slash == std::string::npos || slash == 0 || slash + 1 >= key.size()) continue;
        Preset& q = out[key.substr(0, slash)];
        if (q.name.empty()) {
            q.name = p.name;
            q.style = p.style;
            q.transparent = p.transparent;
            q.gazeDim = p.gazeDim;
            q.game = p.game;
        }
        q.widgets[key.substr(slash + 1)] = w;
    }
    return out;
}

namespace {
// {"index": 1, "value": "Imperial"} for each option, from the saved values (else the default).
JsonObject choices(const std::vector<OptionDef>& defs, const std::map<std::string, int>& values) {
    JsonObject out;
    for (const auto& d : defs) {
        int index = d.defaultIndex;
        const auto it = values.find(d.key);
        if (it != values.end() && it->second >= 0 && it->second < static_cast<int>(d.choices.size())) index = it->second;
        JsonObject c;
        c.SetNamedValue(L"index", JsonValue::CreateNumberValue(index));
        c.SetNamedValue(L"value", JsonValue::CreateStringValue(index < static_cast<int>(d.choices.size()) ? d.choices[index] : L""));
        out.SetNamedValue(winrt::to_hstring(d.key), c);
    }
    return out;
}
}  // namespace

std::string pluginSettingsJson(const std::string& pluginId, const Preset& p, const std::vector<OptionDef>& settings,
                               const std::vector<WidgetInfo>& widgets) {
    JsonObject o;
    o.SetNamedValue(L"plugin", JsonValue::CreateStringValue(winrt::to_hstring(pluginId)));
    o.SetNamedValue(L"preset", JsonValue::CreateStringValue(p.name));
    o.SetNamedValue(L"theme", JsonValue::CreateStringValue(styleKey(p.style)));
    o.SetNamedValue(L"transparent", JsonValue::CreateBooleanValue(p.transparent));
    o.SetNamedValue(L"settings", choices(settings, p.settings));
    JsonObject ws;
    for (const auto& w : widgets) {
        static const Placement kOff;
        const auto it = p.widgets.find(w.id);
        const Placement& pl = it != p.widgets.end() ? it->second : kOff;
        JsonObject j;
        j.SetNamedValue(L"enabled", JsonValue::CreateBooleanValue(pl.enabled));
        j.SetNamedValue(L"options", choices(w.options, pl.options));
        ws.SetNamedValue(winrt::to_hstring(w.id), j);
    }
    o.SetNamedValue(L"widgets", ws);
    return winrt::to_string(o.Stringify());
}

std::string stateToJson(const WidgetState& s) {
    JsonObject o;
    JsonObject active;
    for (const auto& [id, name] : s.activePresets) active.SetNamedValue(winrt::to_hstring(id), JsonValue::CreateStringValue(name));
    o.SetNamedValue(L"activePresets", active);
    JsonObject plugins;
    for (const auto& [id, on] : s.pluginsEnabled) plugins.SetNamedValue(winrt::to_hstring(id), JsonValue::CreateBooleanValue(on));
    o.SetNamedValue(L"plugins", plugins);
    return winrt::to_string(o.Stringify());
}

bool stateFromJson(const std::string& json, WidgetState& s) {
    const auto parsed = parse(json);
    if (!parsed) return false;
    s = WidgetState{};
    s.legacyActivePreset = str(*parsed, L"activePreset");
    if (parsed->HasKey(L"activePresets") && parsed->GetNamedValue(L"activePresets").ValueType() == JsonValueType::Object) {
        for (const auto& kv : parsed->GetNamedObject(L"activePresets")) {
            if (kv.Value().ValueType() == JsonValueType::String) s.activePresets[winrt::to_string(kv.Key())] = kv.Value().GetString().c_str();
        }
    }
    if (parsed->HasKey(L"plugins") && parsed->GetNamedValue(L"plugins").ValueType() == JsonValueType::Object) {
        for (const auto& kv : parsed->GetNamedObject(L"plugins")) {
            if (kv.Value().ValueType() == JsonValueType::Boolean) s.pluginsEnabled[winrt::to_string(kv.Key())] = kv.Value().GetBoolean();
        }
    }
    return true;
}

}  // namespace pd::widgets
