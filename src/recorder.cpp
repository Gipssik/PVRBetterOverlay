#include "recorder.h"

#include <shlobj.h>
#include <wincodec.h>

#include <cstring>
#include <vector>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "log.h"

namespace pd {

using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

namespace {
constexpr DWORD kStopCommandTimeoutMs = 5000;
constexpr DWORD kFinalizeTimeoutMs = 20000;

std::wstring toolkitPath() {
    wchar_t buf[MAX_PATH] = {};
    DWORD size = sizeof buf;
    std::wstring dir = L"C:\\Program Files\\Pimax\\Runtime";
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Pimax", L"RuntimePath", RRF_RT_REG_SZ, nullptr, buf, &size) ==
        ERROR_SUCCESS) {
        dir = buf;
    }
    return dir + L"\\PimaxToolkit.exe";
}

// Runs the toolkit with `args`. With stdoutWrite, its stdout goes there; otherwise output is discarded.
HANDLE launchToolkit(const std::wstring& args, HANDLE stdoutWrite) {
    const std::wstring exe = toolkitPath();
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    si.hStdInput = nullptr;
    si.hStdOutput = stdoutWrite ? stdoutWrite : nul;
    si.hStdError = nul;
    PROCESS_INFORMATION pi{};
    const std::wstring dir = exe.substr(0, exe.find_last_of(L'\\'));
    const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                   dir.c_str(), &si, &pi);
    CloseHandle(nul);
    if (!ok) {
        LOG("recorder: cannot start %ls (error %lu)", exe.c_str(), GetLastError());
        return nullptr;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
}  // namespace

Recorder::~Recorder() {
    if (state() == State::Recording || state() == State::Starting) stop();
    if (m_stopper.joinable()) m_stopper.join();
    if (m_reader.joinable()) m_reader.join();
}

std::wstring Recorder::outputDir() const {
    std::wstring dir;
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_CREATE, nullptr, &path))) dir = path;
    CoTaskMemFree(path);
    if (dir.empty()) dir = L".";
    dir += L"\\PVRBetterOverlay";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void Recorder::start(const RecorderOptions& options) {
    std::unique_lock lock(m_mutex);
    if (m_state != State::Idle) return;
    lock.unlock();
    if (m_reader.joinable()) m_reader.join();
    if (m_stopper.joinable()) m_stopper.join();

    std::wstring args = L"record undistorted --output-dir \"" + outputDir() + L"\" --eye RIGHT --fps " +
                        std::to_wstring(options.fps) + L" --bitrate " + std::to_wstring(options.bitrateMbps) +
                        L"M --json-status --no-analytics";
    if (!options.systemAudio) args += L" --no-audio";
    if (!options.microphone) args += L" --no-mic";

    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &sa, 0)) return;
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
    HANDLE process = launchToolkit(args, writeEnd);
    CloseHandle(writeEnd);
    if (!process) {
        CloseHandle(readEnd);
        finish(true);
        return;
    }
    LOG("recorder: started PimaxToolkit %ls", args.c_str());

    lock.lock();
    m_state = State::Starting;
    m_elapsedMs = 0;
    m_sawStopped = false;
    m_currentFile.clear();
    m_process = process;
    lock.unlock();
    m_reader = std::thread([this, process, readEnd] { readerThread(process, readEnd); });
}

void Recorder::stop() {
    {
        std::lock_guard lock(m_mutex);
        if (m_state != State::Recording && m_state != State::Starting) return;
        m_state = State::Stopping;
    }
    if (m_stopper.joinable()) m_stopper.join();
    m_stopper = std::thread([this] {
        LOG("recorder: sending record stop");
        if (HANDLE stopper = launchToolkit(L"record stop --no-analytics", nullptr)) {
            WaitForSingleObject(stopper, kStopCommandTimeoutMs);
            CloseHandle(stopper);
        }
        HANDLE process = nullptr;
        {
            std::lock_guard lock(m_mutex);
            process = m_process;
        }
        // Give the recorder time to finalize the MP4; only kill it if it hangs.
        if (process && WaitForSingleObject(process, kFinalizeTimeoutMs) == WAIT_TIMEOUT) {
            LOG("recorder: PimaxToolkit did not exit, terminating");
            TerminateProcess(process, 1);
        }
    });
}

void Recorder::readerThread(HANDLE process, HANDLE stdoutRead) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    std::string pending;
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(stdoutRead, buf, sizeof buf, &got, nullptr) && got > 0) {
        pending.append(buf, got);
        size_t nl;
        while ((nl = pending.find('\n')) != std::string::npos) {
            std::string line = pending.substr(0, nl);
            pending.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) handleLine(line);
        }
    }
    CloseHandle(stdoutRead);
    WaitForSingleObject(process, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process, &code);
    LOG("recorder: PimaxToolkit exited with %lu", code);
    bool saved;
    {
        std::lock_guard lock(m_mutex);
        CloseHandle(m_process);
        m_process = nullptr;
        saved = m_sawStopped;
    }
    finish(!saved);
}

void Recorder::handleLine(const std::string& line) {
    JsonObject evt{nullptr};
    if (line.front() != '{' || !JsonObject::TryParse(winrt::to_hstring(line), evt)) return;
    const std::wstring event = evt.HasKey(L"event") ? std::wstring(evt.GetNamedString(L"event", L"")) : L"";
    std::lock_guard lock(m_mutex);
    if (event == L"started") {
        m_state = State::Recording;
        m_currentFile = evt.GetNamedString(L"outputPath", L"");
        LOG("recorder: recording to %ls", m_currentFile.c_str());
    } else if (event == L"progress") {
        m_elapsedMs = static_cast<int>(evt.GetNamedNumber(L"durationMs", m_elapsedMs));
    } else if (event == L"stopped") {
        m_sawStopped = true;
        const std::wstring path(evt.GetNamedString(L"outputPath", m_currentFile.c_str()));
        m_lastSaved = path;
        LOG("recorder: saved %ls", path.c_str());
    } else if (event == L"error") {
        LOG("recorder: error %ls", std::wstring(evt.GetNamedString(L"message", L"?")).c_str());
    }
}

void Recorder::finish(bool failed) {
    std::lock_guard lock(m_mutex);
    m_state = State::Idle;
    m_finishedAt = GetTickCount64();
    m_lastFailed = failed;
}

Recorder::State Recorder::state() const {
    std::lock_guard lock(m_mutex);
    return m_state;
}

int Recorder::elapsedSeconds() const {
    std::lock_guard lock(m_mutex);
    return m_elapsedMs / 1000;
}

std::wstring Recorder::lastSavedFile() const {
    std::lock_guard lock(m_mutex);
    return m_lastSaved;
}

uint64_t Recorder::lastFinishedAt(bool* failed) const {
    std::lock_guard lock(m_mutex);
    if (failed) *failed = m_lastFailed;
    return m_finishedAt;
}

// The mirror frame holds both eyes side by side; each eye's image is pillarboxed with black borders inside
// its half. Keeps the right half's non-black columns and writes them as a PNG.
bool cropRightEye(const std::wstring& source, const std::wstring& target) {
    winrt::com_ptr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())))) return false;
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    winrt::com_ptr<IWICFormatConverter> converter;
    if (FAILED(wic->CreateDecoderFromFilename(source.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                     WICBitmapPaletteTypeCustom))) {
        return false;
    }
    UINT w = 0, h = 0;
    converter->GetSize(&w, &h);
    const UINT half = w / 2;
    std::vector<BYTE> px(static_cast<size_t>(w) * h * 4);
    if (FAILED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(px.size()), px.data()))) return false;

    // Find the content columns of the right half (anything noticeably above black on a few sample rows).
    auto columnHasContent = [&](UINT x) {
        for (UINT y = h / 8; y < h; y += h / 8) {
            const BYTE* p = &px[(static_cast<size_t>(y) * w + x) * 4];
            if (p[0] + p[1] + p[2] > 24) return true;
        }
        return false;
    };
    UINT left = half, right = w - 1;
    while (left < right && !columnHasContent(left)) ++left;
    while (right > left && !columnHasContent(right)) --right;
    if (right - left < half / 4) left = half, right = w - 1;  // nothing detected: keep the whole half
    const UINT cw = right - left + 1;

    std::vector<BYTE> out(static_cast<size_t>(cw) * h * 4);
    for (UINT y = 0; y < h; ++y) {
        std::memcpy(&out[static_cast<size_t>(y) * cw * 4], &px[(static_cast<size_t>(y) * w + left) * 4], cw * 4);
        for (UINT x = 0; x < cw; ++x) out[(static_cast<size_t>(y) * cw + x) * 4 + 3] = 255;  // opaque
    }

    winrt::com_ptr<IWICStream> stream;
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    winrt::com_ptr<IWICBitmapFrameEncode> outFrame;
    if (FAILED(wic->CreateStream(stream.put())) || FAILED(stream->InitializeFromFilename(target.c_str(), GENERIC_WRITE)) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) ||
        FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(outFrame.put(), nullptr)) || FAILED(outFrame->Initialize(nullptr))) {
        return false;
    }
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    outFrame->SetSize(cw, h);
    outFrame->SetPixelFormat(&format);
    const bool ok = SUCCEEDED(outFrame->WritePixels(h, cw * 4, static_cast<UINT>(out.size()), out.data())) &&
                    SUCCEEDED(outFrame->Commit()) && SUCCEEDED(encoder->Commit());
    LOG("screenshot: cropped right eye %ux%u from %ux%u", cw, h, w, h);
    return ok;
}

Screenshotter::~Screenshotter() {
    if (m_thread.joinable()) m_thread.join();
}

void Screenshotter::capture() {
    if (m_busy) return;
    if (m_thread.joinable()) m_thread.join();
    m_busy = true;

    std::wstring dir;
    PWSTR pictures = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, KF_FLAG_CREATE, nullptr, &pictures))) dir = pictures;
    CoTaskMemFree(pictures);
    if (dir.empty()) dir = L".";
    dir += L"\\PVRBetterOverlay";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"\\PVRBetterOverlay_%04d%02d%02d_%02d%02d%02d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
             t.wSecond);
    const std::wstring path = dir + name;

    m_thread = std::thread([this, path] {
        // This toolkit build has no "screenshot" command (Pimax Play's code is ahead of it), but it can dump
        // one frame of the undistorted mirror: both eyes side by side. Crop the right eye out of that.
        wchar_t tempRoot[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tempRoot);
        const std::wstring temp = std::wstring(tempRoot) + L"PVRBetterOverlay-shot-" + std::to_wstring(GetTickCount64());
        CreateDirectoryW(temp.c_str(), nullptr);
        const std::wstring args = L"mirror undistorted \"" + temp + L"\" 1 --no-analytics";
        LOG("screenshot: PimaxToolkit %ls", args.c_str());
        bool ok = false;
        if (HANDLE process = launchToolkit(args, nullptr)) {
            if (WaitForSingleObject(process, 20000) == WAIT_TIMEOUT) {
                LOG("screenshot: timed out");
                TerminateProcess(process, 1);
            }
            CloseHandle(process);  // its exit code is unreliable (non-zero even on success); check the file
            WIN32_FIND_DATAW fd{};
            HANDLE find = FindFirstFileW((temp + L"\\frame_*.png").c_str(), &fd);
            if (find != INVALID_HANDLE_VALUE) {
                FindClose(find);
                const std::wstring frame = temp + L"\\" + fd.cFileName;
                ok = cropRightEye(frame, path);
                DeleteFileW(frame.c_str());
            }
            LOG("screenshot: %ls", ok ? path.c_str() : L"failed (no frame)");
        }
        RemoveDirectoryW(temp.c_str());
        m_failed = !ok;
        m_finishedAt = GetTickCount64();
        m_busy = false;
    });
}

uint64_t Screenshotter::lastFinishedAt(bool* failed) const {
    if (failed) *failed = m_failed;
    return m_finishedAt;
}

}  // namespace pd
