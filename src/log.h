#pragma once

#include <string>

namespace pd {

// %LOCALAPPDATA%\PVRBetterOverlay (created if missing). Settings and logs live here, not in Pimax's folder.
std::wstring appDataDir();

void logInit(const std::wstring& dir);
void logf(const char* fmt, ...);

}  // namespace pd

#define LOG(...) ::pd::logf(__VA_ARGS__)
