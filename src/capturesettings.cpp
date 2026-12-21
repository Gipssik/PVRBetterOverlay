#include "capturesettings.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <vector>

namespace pd {

namespace {
std::wstring lower(std::wstring_view s) {
    std::wstring out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return out;
}

// CommandLineToArgvW's rules, enough for an exe path in quotes followed by plain words.
std::vector<std::wstring> splitCommandLine(std::wstring_view line) {
    std::vector<std::wstring> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == L' ' || line[i] == L'\t')) ++i;
        if (i >= line.size()) break;
        std::wstring word;
        bool quoted = false;
        while (i < line.size() && (quoted || (line[i] != L' ' && line[i] != L'\t'))) {
            if (line[i] == L'"') {
                quoted = !quoted;
            } else {
                word += line[i];
            }
            ++i;
        }
        out.push_back(word);
    }
    return out;
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

size_t skipSpace(const std::string& s, size_t i) {
    while (i < s.size() && isSpace(s[i])) ++i;
    return i;
}

// Past the closing quote of the string that starts at i, or npos.
size_t skipString(const std::string& s, size_t i) {
    for (++i; i < s.size(); ++i) {
        if (s[i] == '\\') {
            ++i;
        } else if (s[i] == '"') {
            return i + 1;
        }
    }
    return std::string::npos;
}

// Past the value that starts at i, or npos.
size_t skipValue(const std::string& s, size_t i) {
    if (i >= s.size()) return std::string::npos;
    if (s[i] == '"') return skipString(s, i);
    if (s[i] == '{' || s[i] == '[') {
        int depth = 0;
        while (i < s.size()) {
            const char c = s[i];
            if (c == '"') {
                i = skipString(s, i);
                if (i == std::string::npos) return i;
                continue;
            }
            if (c == '{' || c == '[') ++depth;
            if ((c == '}' || c == ']') && --depth == 0) return i + 1;
            ++i;
        }
        return std::string::npos;
    }
    size_t j = i;
    while (j < s.size() && s[j] != ',' && s[j] != '}' && s[j] != ']' && !isSpace(s[j])) ++j;
    return j == i ? std::string::npos : j;
}

std::wstring stripTrailingSlashes(std::wstring s) {
    while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}
}  // namespace

std::optional<std::wstring> normalizeResolution(std::wstring_view value) {
    const std::wstring v = lower(value);
    if (v == L"auto" || value == L"自动") return L"auto";
    if (v == L"1080p") return L"1080p";
    if (v == L"1440p") return L"1440p";
    if (v == L"2160p" || v == L"4k" || v == L"4k(2160p)" || v == L"4k (2160p)") return L"2160p";
    return std::nullopt;
}

std::optional<std::wstring> normalizeAspect(std::wstring_view value) {
    if (value == L"original" || value == L"16:9" || value == L"21:9" || value == L"9:16") return std::wstring(value);
    return std::nullopt;
}

std::optional<std::wstring> normalizeEye(std::wstring_view value) {
    if (value == L"left" || value == L"right" || value == L"both") return std::wstring(value);
    return std::nullopt;
}

std::optional<int> normalizeFps(std::wstring_view value) {
    if (value == L"30" || value == L"30FPS") return 30;
    if (value == L"60" || value == L"60FPS") return 60;
    return std::nullopt;
}

int clampBitrate(double mbps) {
    if (!std::isfinite(mbps)) return 20;
    return static_cast<int>(std::lround(std::clamp(mbps, 5.0, 50.0)));
}

VideoSize videoSize(std::wstring_view resolution) {
    if (resolution == L"1080p") return {1920, 1080};
    if (resolution == L"1440p") return {2560, 1440};
    if (resolution == L"2160p") return {3840, 2160};
    return {};
}

std::wstring recordArguments(const CaptureSettings& s, const std::wstring& outputDir, bool silent) {
    std::wstring args = L"record undistorted --output-dir \"" + stripTrailingSlashes(outputDir) + L"\"";
    args += L" --eye " + normalizeEye(s.eye).value_or(L"right");
    args += L" --video-aspect " + normalizeAspect(s.aspect).value_or(L"original");
    args += L" --fps " + std::to_wstring(s.fps == 30 ? 30 : 60);
    args += L" --bitrate " + std::to_wstring(clampBitrate(s.bitrateMbps) * 1000) + L"k";
    const VideoSize size = videoSize(s.resolution);
    if (size.width > 0) args += L" --width " + std::to_wstring(size.width) + L" --height " + std::to_wstring(size.height);
    if (silent) {
        args += L" --no-audio --no-mic";
    } else if (!s.mic) {
        args += L" --no-mic";
    }
    if (s.watermark) args += L" --watermark 1";
    args += L" --json-status --no-analytics";
    return args;
}

bool isMirrorCaptureCommand(std::wstring_view commandLine) {
    const auto words = splitCommandLine(commandLine);
    if (words.size() < 2) return false;
    const std::wstring command = lower(words[1]);
    const std::wstring sub = words.size() > 2 ? lower(words[2]) : L"";
    if (command == L"record") return sub != L"stop";
    if (command == L"replay") return sub != L"stop" && sub != L"save";
    return command == L"mirror" || command == L"screenshot";
}

bool setJsonValue(std::string& json, std::string_view key, std::string_view rawValue) {
    size_t i = 0;
    if (json.compare(0, 3, "\xEF\xBB\xBF") == 0) i = 3;
    i = skipSpace(json, i);
    if (i >= json.size() || json[i] != '{') return false;
    const size_t open = i++;
    std::string indent;  // the whitespace before the first key: new keys get the same
    bool any = false;
    size_t lastEnd = open + 1;
    for (;;) {
        const size_t gap = i;
        i = skipSpace(json, i);
        if (i >= json.size()) return false;
        if (json[i] == '}') break;
        if (json[i] != '"') return false;
        if (!any) indent = json.substr(gap, i - gap);
        const size_t keyEnd = skipString(json, i);
        if (keyEnd == std::string::npos) return false;
        const std::string_view name(json.data() + i + 1, keyEnd - i - 2);
        i = skipSpace(json, keyEnd);
        if (i >= json.size() || json[i] != ':') return false;
        i = skipSpace(json, i + 1);
        const size_t valueEnd = skipValue(json, i);
        if (valueEnd == std::string::npos) return false;
        if (name == key) {
            json.replace(i, valueEnd - i, rawValue);
            return true;
        }
        any = true;
        lastEnd = valueEnd;
        i = skipSpace(json, valueEnd);
        if (i < json.size() && json[i] == ',') {
            ++i;
            continue;
        }
        if (i < json.size() && json[i] == '}') break;
        return false;
    }
    const std::string member = "\"" + std::string(key) + "\": " + std::string(rawValue);
    if (any) {
        json.insert(lastEnd, "," + (indent.empty() ? std::string(" ") : indent) + member);
    } else {
        json.insert(open + 1, member);
    }
    return true;
}

std::string jsonString(std::wstring_view text) {
    std::string out = "\"";
    for (size_t i = 0; i < text.size(); ++i) {
        uint32_t c = text[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00);
        }
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 0x20) {
            static const char* kHex = "0123456789abcdef";
            out += "\\u00";
            out += kHex[c >> 4];
            out += kHex[c & 15];
        } else if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    out += '"';
    return out;
}

}  // namespace pd
