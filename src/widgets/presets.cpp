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
const wchar_t* styleKey(Style s) {
    switch (s) {
        case Style::Broadcast: return L"broadcast";
        case Style::Instrument: return L"instrument";
        case Style::Float: return L"float";
        default: return L"minimal";
    }
}
Style styleFromKey(const std::wstring& k) {
    if (k == L"broadcast") return Style::Broadcast;
    if (k == L"instrument" || k == L"hologram") return Style::Instrument;  // hologram: an earlier look
    if (k == L"float") return Style::Float;
    return Style::Minimal;  // also "glass", an earlier look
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
    o.SetNamedValue(L"name", JsonValue::CreateStringValue(p.name));
    o.SetNamedValue(L"style", JsonValue::CreateStringValue(styleKey(p.style)));
    o.SetNamedValue(L"gazeDim", JsonValue::CreateBooleanValue(p.gazeDim));
    o.SetNamedValue(L"game", JsonValue::CreateStringValue(p.game));
    // Cockpit positions are relative to the recentered pose (where you looked when you last held Home).
    o.SetNamedValue(L"positions", JsonValue::CreateStringValue(L"recentered"));
    JsonObject widgets;
    for (const auto& [key, w] : p.widgets) {
        JsonObject j;
        j.SetNamedValue(L"enabled", JsonValue::CreateBooleanValue(w.enabled));
        j.SetNamedValue(L"anchor", JsonValue::CreateStringValue(w.anchor == Anchor::Head ? L"head" : L"world"));
        if (w.placed) {
            j.SetNamedValue(L"position", numbers({w.pose.position.x, w.pose.position.y, w.pose.position.z}));
            j.SetNamedValue(L"orientation",
                            numbers({w.pose.orientation.x, w.pose.orientation.y, w.pose.orientation.z, w.pose.orientation.w}));
        }
        if (w.widthM > 0) j.SetNamedValue(L"width", JsonValue::CreateNumberValue(w.widthM));
        j.SetNamedValue(L"opacity", JsonValue::CreateNumberValue(kOpacities[std::clamp(w.opacity, 0, kOpacityCount - 1)]));
        j.SetNamedValue(L"locked", JsonValue::CreateBooleanValue(w.locked));
        JsonObject options;
        for (const auto& [k, v] : w.options) options.SetNamedValue(winrt::to_hstring(k), JsonValue::CreateNumberValue(v));
        j.SetNamedValue(L"options", options);
        widgets.SetNamedValue(winrt::to_hstring(key), j);
    }
    o.SetNamedValue(L"widgets", widgets);
    return winrt::to_string(o.Stringify());
}

bool presetFromJson(const std::string& json, Preset& p) {
    const auto parsed = parse(json);
    if (!parsed) return false;
    const JsonObject& o = *parsed;
    p = Preset{};
    p.name = str(o, L"name");
    p.style = styleFromKey(str(o, L"style", L"minimal"));
    p.gazeDim = boolean(o, L"gazeDim", false);
    p.game = str(o, L"game");
    // Earlier presets kept cockpit positions in raw tracking space, which moves between runs: those widgets
    // go back to their default spots (relative to the recentered pose), keeping their size.
    const bool recentered = str(o, L"positions") == L"recentered";
    if (o.HasKey(L"widgets") && o.GetNamedValue(L"widgets").ValueType() == JsonValueType::Object) {
        for (const auto& kv : o.GetNamedObject(L"widgets")) {
            if (kv.Value().ValueType() != JsonValueType::Object) continue;
            const JsonObject j = kv.Value().GetObject();
            Placement w;
            w.enabled = boolean(j, L"enabled", false);
            w.anchor = str(j, L"anchor") == L"head" ? Anchor::Head : Anchor::World;
            float pos[3], rot[4];
            if (readNumbers(j, L"position", pos, 3) && readNumbers(j, L"orientation", rot, 4)) {
                const float len = std::sqrt(rot[0] * rot[0] + rot[1] * rot[1] + rot[2] * rot[2] + rot[3] * rot[3]);
                if (len > 1e-3f) {
                    w.pose.position = {pos[0], pos[1], pos[2]};
                    w.pose.orientation = {rot[0] / len, rot[1] / len, rot[2] / len, rot[3] / len};
                    w.placed = recentered || w.anchor == Anchor::Head;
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
    return true;
}

std::string stateToJson(const WidgetState& s) {
    JsonObject o;
    o.SetNamedValue(L"activePreset", JsonValue::CreateStringValue(s.activePreset));
    JsonObject plugins;
    for (const auto& [id, on] : s.pluginsEnabled) plugins.SetNamedValue(winrt::to_hstring(id), JsonValue::CreateBooleanValue(on));
    o.SetNamedValue(L"plugins", plugins);
    return winrt::to_string(o.Stringify());
}

bool stateFromJson(const std::string& json, WidgetState& s) {
    const auto parsed = parse(json);
    if (!parsed) return false;
    s = WidgetState{};
    s.activePreset = str(*parsed, L"activePreset");
    if (parsed->HasKey(L"plugins") && parsed->GetNamedValue(L"plugins").ValueType() == JsonValueType::Object) {
        for (const auto& kv : parsed->GetNamedObject(L"plugins")) {
            if (kv.Value().ValueType() == JsonValueType::Boolean) s.pluginsEnabled[winrt::to_string(kv.Key())] = kv.Value().GetBoolean();
        }
    }
    return true;
}

}  // namespace pd::widgets
