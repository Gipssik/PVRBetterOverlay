#pragma once

// Pure helpers for the GitHub updater (no Windows or network code), so they can be unit tested.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pd {

struct Version {
    int major = 0, minor = 0, patch = 0;
    auto operator<=>(const Version&) const = default;
};

// "v1.2.3", "1.2.3", "1.2" (patch 0). Anything after the numbers ("-beta", "+meta") is ignored.
std::optional<Version> parseVersion(std::string_view text);
std::string toString(const Version& v);

// GitHub release notes (Markdown, usually from --generate-notes) as a few plain lines for the headset:
// headings and bullets lose their markup, "by @user in https://..." attributions and the
// "Full Changelog" link are dropped, blank lines are skipped.
std::vector<std::wstring> releaseNoteLines(const std::wstring& markdown, size_t maxLines);

}  // namespace pd
