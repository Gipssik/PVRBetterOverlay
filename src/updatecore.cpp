#include "updatecore.h"

#include <cwctype>

namespace pd {

std::optional<Version> parseVersion(std::string_view text) {
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    if (i < text.size() && (text[i] == 'v' || text[i] == 'V')) ++i;

    int parts[3] = {0, 0, 0};
    int count = 0;
    while (count < 3) {
        if (i >= text.size() || text[i] < '0' || text[i] > '9') break;
        long value = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
            value = value * 10 + (text[i] - '0');
            if (value > 1'000'000) return std::nullopt;
            ++i;
        }
        parts[count++] = static_cast<int>(value);
        if (count < 3 && i < text.size() && text[i] == '.') {
            ++i;
        } else {
            break;
        }
    }
    if (count < 2) return std::nullopt;
    return Version{parts[0], parts[1], parts[2]};
}

std::string toString(const Version& v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

namespace {
std::wstring trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::iswspace(s[a])) ++a;
    while (b > a && std::iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

void removeAll(std::wstring& s, const std::wstring& what) {
    for (size_t p; (p = s.find(what)) != std::wstring::npos;) s.erase(p, what.size());
}
}  // namespace

std::vector<std::wstring> releaseNoteLines(const std::wstring& markdown, size_t maxLines) {
    std::vector<std::wstring> lines;
    size_t start = 0;
    while (start <= markdown.size() && lines.size() < maxLines) {
        size_t end = markdown.find(L'\n', start);
        if (end == std::wstring::npos) end = markdown.size();
        std::wstring line = trim(markdown.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line.find(L"Full Changelog") != std::wstring::npos) continue;

        // GitHub's generated notes: "* Fix the thing by @someone in https://github.com/.../pull/12"
        if (const size_t by = line.find(L" by @"); by != std::wstring::npos) line.erase(by);
        if (const size_t in = line.find(L" in https://"); in != std::wstring::npos) line.erase(in);

        bool bullet = false;
        if (line.rfind(L"* ", 0) == 0 || line.rfind(L"- ", 0) == 0) {
            bullet = true;
            line.erase(0, 2);
        } else {
            size_t hashes = 0;
            while (hashes < line.size() && line[hashes] == L'#') ++hashes;
            if (hashes > 0) line.erase(0, hashes);
        }
        removeAll(line, L"**");
        removeAll(line, L"`");
        line = trim(line);
        if (line.empty()) continue;
        lines.push_back(bullet ? L"• " + line : line);
        if (start > markdown.size()) break;
    }
    return lines;
}

}  // namespace pd
