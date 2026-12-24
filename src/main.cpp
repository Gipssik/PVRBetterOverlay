#include <windows.h>
#include <shellapi.h>

#include <exception>
#include <string>

#include <winrt/base.h>

#include "diagnostics.h"
#include "log.h"
#include "overlay.h"
#include "recorder.h"
#include "updater.h"

namespace {
bool isElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof elevation, &size) != 0;
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

void logStartup() {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    LOG("==== PVRBetterOverlay %s starting: pid %lu, session %lu, elevated %d", PD_VERSION, GetCurrentProcessId(), session,
        isElevated());
    LOG("exe: %ls", exe);
    LOG("cmdline: %ls", GetCommandLineW());
}
}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Physical pixels everywhere, so monitor rects, capture sizes and SetCursorPos all agree.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    pd::logInit(pd::appDataDir());
    logStartup();

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring mode = argc > 1 ? argv[1] : L"";
    std::wstring arg = argc > 2 ? argv[2] : pd::appDataDir();
    std::wstring arg2 = argc > 3 ? argv[3] : pd::appDataDir();
    const std::wstring arg2Raw = argc > 3 ? argv[3] : L"";
    LocalFree(argv);

    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        if (mode == L"--test-capture") return pd::runCaptureTest(arg);
        if (mode == L"--test-windows") return pd::runWindowsTest(arg, arg2Raw);
        if (mode == L"--probe") return pd::runProbe();
        if (mode == L"--test-system") return pd::runSystemTest();
        if (mode == L"--preview-environment") return pd::runEnvironmentPreview(arg);
        if (mode == L"--preview-panel") return pd::runPanelPreview(arg);
        if (mode == L"--preview-widgets") return pd::runWidgetPreview(arg);
        if (mode == L"--test-plugin") return pd::runPluginTest(arg, arg2);
        if (mode == L"--install-plugin") return pd::runInstallPlugin(arg);
        if (mode == L"--preview-controllers") return pd::runControllerPreview(arg);
        if (mode == L"--crop-eye") return pd::cropEye(arg, arg2, L"right", false) ? 0 : 1;
        if (mode == L"--games") return pd::runGamesList(arg);
        if (mode == L"--quality-test") return pd::runQualityTest(arg);
        if (mode == L"--capture-settings") return pd::runCaptureSettings(argc > 2 ? arg : L"0");
        if (mode == L"--service-probe") return pd::runServiceProbe(arg);
        if (mode == L"--watch-input") return pd::runInputWatch(argc > 2 ? arg : L"");
        if (mode == L"--extract-frames") return pd::runExtractFrames(arg, arg2);
        if (mode == L"--check-update") return pd::Updater::runCheck();
        if (mode == L"--update-now") return pd::Updater::runCheck(true);
        if (!mode.empty()) {
            // Never fall through to overlay mode by accident: a second overlay would connect to the runtime.
            LOG("unknown option %ls, exiting", mode.c_str());
            return 64;
        }

        // Finishes (or rolls back) an update installed by the previous run.
        if (!pd::Updater::startup()) return 3;

        pd::Overlay overlay;
        if (!overlay.initialize()) {
            LOG("initialization failed, exiting (pi_server will restart us)");
            return 1;
        }
        return overlay.run();
    } catch (const winrt::hresult_error& e) {
        LOG("fatal: 0x%08lx %ls", static_cast<unsigned long>(e.code()), e.message().c_str());
    } catch (const std::exception& e) {
        LOG("fatal: %s", e.what());
    }
    return 2;
}
