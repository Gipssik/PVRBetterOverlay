#include "widgets/pluginhost.h"

#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "log.h"
#include "pvrbo_plugin.h"
#include "widgets/presets.h"

namespace pd::widgets {

using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

namespace {
constexpr int kMaxFailures = 3;
constexpr int kMaxSide = 4096;

bool validId(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (const char c : id) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-')) return false;
    }
    return id != "." && id != ".." && id.rfind("builtin", 0) != 0;  // "builtin.*" is ours
}

std::wstring jstr(const JsonObject& o, const wchar_t* key) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::String) return {};
    return std::wstring(o.GetNamedString(key));
}
double jnum(const JsonObject& o, const wchar_t* key, double fallback) {
    if (!o.HasKey(key) || o.GetNamedValue(key).ValueType() != JsonValueType::Number) return fallback;
    return o.GetNamedNumber(key);
}

// "settings" / a widget's "options": choices the overlay shows and saves in the plugin's presets.
bool parseOptions(const JsonObject& o, const wchar_t* key, size_t max, std::vector<OptionDef>& out, std::wstring& error) {
    if (!o.HasKey(key)) return true;
    const std::wstring where = std::wstring(L"plugin.json: \"") + key + L"\"";
    if (o.GetNamedValue(key).ValueType() != JsonValueType::Array) {
        error = where + L" must be a list";
        return false;
    }
    for (const auto& v : o.GetNamedArray(key)) {
        if (v.ValueType() != JsonValueType::Object) continue;
        const JsonObject j = v.GetObject();
        OptionDef d;
        d.key = toUtf8(jstr(j, L"id"));
        if (!validId(d.key)) {
            error = where + L": an entry's \"id\" is missing or invalid";
            return false;
        }
        d.label = jstr(j, L"label");
        if (d.label.empty()) d.label = fromUtf8(d.key);
        if (j.HasKey(L"choices") && j.GetNamedValue(L"choices").ValueType() == JsonValueType::Array) {
            for (const auto& c : j.GetNamedArray(L"choices")) {
                if (c.ValueType() == JsonValueType::String) d.choices.emplace_back(c.GetString());
            }
        }
        if (d.choices.size() < 2 || d.choices.size() > 6) {
            error = where + L": \"" + d.label + L"\" needs 2 to 6 choices";
            return false;
        }
        d.defaultIndex = std::clamp(static_cast<int>(jnum(j, L"default", 0)), 0, static_cast<int>(d.choices.size()) - 1);
        for (const auto& other : out) {
            if (other.key == d.key) {
                error = where + L": \"" + fromUtf8(d.key) + L"\" is there twice";
                return false;
            }
        }
        out.push_back(std::move(d));
    }
    if (out.size() > max) {
        error = where + L" has more than " + std::to_wstring(max) + L" entries";
        return false;
    }
    return true;
}

bool parseShortcuts(const JsonObject& o, std::vector<ShortcutDef>& out, std::wstring& error) {
    if (!o.HasKey(L"shortcuts")) return true;
    const std::wstring where = L"plugin.json: \"shortcuts\"";
    if (o.GetNamedValue(L"shortcuts").ValueType() != JsonValueType::Array) {
        error = where + L" must be a list";
        return false;
    }
    for (const auto& v : o.GetNamedArray(L"shortcuts")) {
        // Every entry counts: the plugin gets presses by an entry's place in the list.
        ShortcutDef d;
        if (v.ValueType() == JsonValueType::Object) {
            const JsonObject j = v.GetObject();
            d = {toUtf8(jstr(j, L"id")), jstr(j, L"name"), jstr(j, L"description")};
        }
        if (!validId(d.id)) {
            error = where + L": an entry's \"id\" is missing or invalid";
            return false;
        }
        if (d.name.empty()) d.name = fromUtf8(d.id);
        for (const auto& other : out) {
            if (other.id == d.id) {
                error = where + L": \"" + fromUtf8(d.id) + L"\" is there twice";
                return false;
            }
        }
        out.push_back(std::move(d));
    }
    if (out.size() > kMaxPluginShortcuts) {
        error = where + L" has more than " + std::to_wstring(kMaxPluginShortcuts) + L" entries";
        return false;
    }
    return true;
}

std::wstring sectionName(const std::string& plugin, const std::string& widget) {
    return L"Local\\PVRBetterOverlay.Plugin." + fromUtf8(plugin) + L"." + fromUtf8(widget);
}

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
bool isDir(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

// Runs a program and waits for it (tar, robocopy). Returns its exit code, or -1.
int runAndWait(const std::wstring& exe, std::wstring cmd, DWORD timeoutMs = 60000) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return -1;
    }
    CloseHandle(pi.hThread);
    DWORD code = static_cast<DWORD>(-1);
    if (WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

std::wstring systemExe(const wchar_t* name) {
    wchar_t dir[MAX_PATH] = {};
    GetSystemDirectoryW(dir, MAX_PATH);
    return std::wstring(dir) + L"\\" + name;
}

bool deleteTree(const std::wstring& dir) {
    // SHFileOperation wants a double-NUL-terminated list.
    std::wstring from = dir;
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NO_UI;
    return SHFileOperationW(&op) == 0;
}

bool copyTree(const std::wstring& from, const std::wstring& to) {
    std::wstring src = from + L"\\*";
    src.push_back(L'\0');
    std::wstring dst = to;
    dst.push_back(L'\0');
    CreateDirectoryW(to.c_str(), nullptr);
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_COPY;
    op.pFrom = src.c_str();
    op.pTo = dst.c_str();
    op.fFlags = FOF_NO_UI;
    return SHFileOperationW(&op) == 0;
}

// The folder holding plugin.json: `dir` itself, or its only subfolder (zips often wrap one).
std::wstring manifestFolder(const std::wstring& dir) {
    if (exists(dir + L"\\plugin.json")) return dir;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    std::wstring found;
    int folders = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) {
                ++folders;
                found = dir + L"\\" + fd.cFileName;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return folders == 1 && exists(found + L"\\plugin.json") ? found : std::wstring();
}

// A zip's central directory (at its end) names every file: look for plugin.json there without unpacking.
bool zipHasManifest(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    const LONGLONG tail = std::min<LONGLONG>(size.QuadPart, 256 * 1024);
    std::string buf(static_cast<size_t>(tail), '\0');
    LARGE_INTEGER at{};
    at.QuadPart = size.QuadPart - tail;
    DWORD read = 0;
    const bool ok = SetFilePointerEx(f, at, nullptr, FILE_BEGIN) && ReadFile(f, buf.data(), static_cast<DWORD>(tail), &read, nullptr);
    CloseHandle(f);
    return ok && buf.find("plugin.json") != std::string::npos;
}

std::wstring tempFolder() {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    wchar_t name[64];
    swprintf(name, 64, L"pvrbo-plugin-%lu-%llu", GetCurrentProcessId(), GetTickCount64());
    const std::wstring dir = std::wstring(tmp) + name;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
}  // namespace

bool parseManifest(const std::string& json, PluginManifest& m, std::wstring& error) {
    JsonObject o{nullptr};
    if (json.empty() || !JsonObject::TryParse(winrt::to_hstring(json), o)) {
        error = L"plugin.json is not valid JSON";
        return false;
    }
    m = PluginManifest{};
    m.id = toUtf8(jstr(o, L"id"));
    if (!validId(m.id)) {
        error = L"plugin.json: \"id\" must be 1-64 characters of a-z, 0-9, '.', '_', '-' (and not builtin.*)";
        return false;
    }
    const int protocol = static_cast<int>(jnum(o, L"protocol", 1));
    if (protocol != PVRBO_PROTOCOL_VERSION) {
        error = L"plugin.json: protocol " + std::to_wstring(protocol) + L" is not supported (this overlay speaks 1)";
        return false;
    }
    m.name = jstr(o, L"name");
    if (m.name.empty()) m.name = fromUtf8(m.id);
    m.version = jstr(o, L"version");
    m.author = jstr(o, L"author");
    m.description = jstr(o, L"description");
    if (o.HasKey(L"run") && o.GetNamedValue(L"run").ValueType() == JsonValueType::Object) {
        const JsonObject run = o.GetNamedObject(L"run");
        m.exe = jstr(run, L"exe");
        if (run.HasKey(L"args") && run.GetNamedValue(L"args").ValueType() == JsonValueType::Array) {
            for (const auto& a : run.GetNamedArray(L"args")) {
                if (a.ValueType() == JsonValueType::String) m.args.emplace_back(a.GetString());
            }
        }
    }
    if (m.exe.empty()) {
        error = L"plugin.json: \"run.exe\" is missing";
        return false;
    }
    if (o.HasKey(L"widgets") && o.GetNamedValue(L"widgets").ValueType() == JsonValueType::Array) {
        for (const auto& v : o.GetNamedArray(L"widgets")) {
            if (v.ValueType() != JsonValueType::Object) continue;
            const JsonObject w = v.GetObject();
            WidgetInfo info;
            info.id = toUtf8(jstr(w, L"id"));
            if (!validId(info.id)) {
                error = L"plugin.json: a widget's \"id\" is missing or invalid";
                return false;
            }
            info.name = jstr(w, L"name");
            if (info.name.empty()) info.name = fromUtf8(info.id);
            info.description = jstr(w, L"description");
            info.width = static_cast<int>(jnum(w, L"width", 0));
            info.height = static_cast<int>(jnum(w, L"height", 0));
            if (info.width < 16 || info.height < 16 || info.width > kMaxSide || info.height > kMaxSide) {
                error = L"plugin.json: widget \"" + info.name + L"\" needs a width and height of 16-4096 pixels";
                return false;
            }
            info.defaultWidthM = static_cast<float>(std::clamp(jnum(w, L"widthMeters", 0.25), 0.05, 2.0));
            info.needsSim = w.HasKey(L"onlyWhileDriving") && w.GetNamedValue(L"onlyWhileDriving").ValueType() == JsonValueType::Boolean
                                ? w.GetNamedBoolean(L"onlyWhileDriving")
                                : false;
            info.defaultForward = 0.85f;
            info.defaultUp = -0.15f;
            if (!parseOptions(w, L"options", 3, info.options, error)) return false;
            m.widgets.push_back(std::move(info));
        }
    }
    if (m.widgets.empty()) {
        error = L"plugin.json: \"widgets\" lists no widget";
        return false;
    }
    if (!parseShortcuts(o, m.shortcuts, error)) return false;
    return parseOptions(o, L"settings", 12, m.settings, error);
}

std::wstring PluginHost::settingsFile(const std::string& id) const {
    return m_settingsDir.empty() ? std::wstring() : m_settingsDir + L"\\" + fromUtf8(id) + L".json";
}

void PluginHost::settingsChanged(const std::string& id) {
    const auto it = m_running.find(id);
    if (it == m_running.end()) return;
    for (auto& [widget, s] : it->second.sections) {
        if (s.view) InterlockedIncrement(reinterpret_cast<volatile LONG*>(&static_cast<PvrboFrameHeader*>(s.view)->settings_seq));
    }
}

static_assert(kMaxPluginShortcuts == PVRBO_MAX_SHORTCUTS);
void PluginHost::shortcutPressed(const std::string& id, size_t index) {
    const auto it = m_running.find(id);
    if (it == m_running.end() || index >= kMaxPluginShortcuts) return;
    for (auto& [widget, s] : it->second.sections) {
        if (s.view) InterlockedIncrement(reinterpret_cast<volatile LONG*>(&static_cast<PvrboFrameHeader*>(s.view)->shortcut_presses[index]));
    }
}

PluginHost::PluginHost() {
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    }
}

PluginHost::~PluginHost() {
    for (auto& [id, r] : m_running) stop(r);
    if (m_job) CloseHandle(m_job);
}

void PluginHost::scan(const std::wstring& dir) {
    CreateDirectoryW(dir.c_str(), nullptr);
    std::vector<PluginManifest> found;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            const std::wstring folder = dir + L"\\" + fd.cFileName;
            PluginManifest m;
            std::wstring error;
            if (!parseManifest(readTextFile(folder + L"\\plugin.json"), m, error)) {
                LOG("plugins: %ls skipped: %ls", fd.cFileName, error.c_str());
                continue;
            }
            if (std::any_of(found.begin(), found.end(), [&](const auto& o) { return o.id == m.id; })) {
                LOG("plugins: %ls skipped: id %s is used twice", fd.cFileName, m.id.c_str());
                continue;
            }
            m.folder = folder;
            found.push_back(std::move(m));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    // Plugins that went away stop.
    for (auto& [id, r] : m_running) {
        if (std::none_of(found.begin(), found.end(), [&](const auto& m) { return m.id == id; })) stop(r);
    }
    m_manifests = std::move(found);
    LOG("plugins: %zu found in %ls", m_manifests.size(), dir.c_str());
}

const PluginManifest* PluginHost::find(const std::string& id) const {
    for (const auto& m : m_manifests) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

void PluginHost::setEnabled(const std::string& id, bool enabled) {
    const PluginManifest* m = find(id);
    if (!m) return;
    Running& r = m_running[id];
    if (r.enabled == enabled) return;
    r.enabled = enabled;
    r.failures = 0;
    if (enabled) {
        start(*m, r);
    } else {
        stop(r);
        r.status = Status::Off;
    }
}

PluginHost::Status PluginHost::status(const std::string& id) const {
    const auto it = m_running.find(id);
    return it == m_running.end() ? Status::Off : it->second.status;
}

std::wstring PluginHost::statusText(const std::string& id) const {
    const auto it = m_running.find(id);
    if (it == m_running.end()) return L"Off";
    switch (it->second.status) {
        case Status::Off: return L"Off";
        case Status::Starting: return L"Starting";
        case Status::Running: return L"Running";
        case Status::Crashed: return L"Stopped unexpectedly, restarting";
        case Status::Failed: return it->second.message.empty() ? L"Failed" : it->second.message;
    }
    return L"";
}

void PluginHost::createSections(const PluginManifest& m, Running& r) {
    for (const auto& w : m.widgets) {
        if (r.sections.count(w.id)) continue;
        Section s;
        s.size = sizeof(PvrboFrameHeader) + static_cast<size_t>(w.width) * w.height * 4;
        s.mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(s.size),
                                       sectionName(m.id, w.id).c_str());
        if (!s.mapping) {
            LOG("plugins: %s: cannot create the section for %s (error %lu)", m.id.c_str(), w.id.c_str(), GetLastError());
            continue;
        }
        s.view = MapViewOfFile(s.mapping, FILE_MAP_ALL_ACCESS, 0, 0, s.size);
        if (!s.view) {
            CloseHandle(s.mapping);
            continue;
        }
        auto* h = static_cast<PvrboFrameHeader*>(s.view);
        std::memset(h, 0, sizeof *h);
        h->magic = PVRBO_MAGIC;
        h->version = PVRBO_PROTOCOL_VERSION;
        h->width = w.width;
        h->height = w.height;
        h->stride = w.width * 4;
        r.sections[w.id] = s;
    }
}

void PluginHost::closeSections(Running& r) {
    for (auto& [id, s] : r.sections) {
        if (s.view) UnmapViewOfFile(s.view);
        if (s.mapping) CloseHandle(s.mapping);
    }
    r.sections.clear();
}

void PluginHost::start(const PluginManifest& m, Running& r) {
    createSections(m, r);
    // The program: in the plugin's folder, else on PATH (an interpreter).
    std::wstring exe;
    if (m.exe.find(L"..") == std::wstring::npos) {
        exe = m.folder + L"\\" + m.exe;
        if (!exists(exe)) {
            wchar_t found[MAX_PATH] = {};
            exe = SearchPathW(nullptr, m.exe.c_str(), L".exe", MAX_PATH, found, nullptr) ? found : L"";
        }
    }
    if (exe.empty()) {
        r.status = Status::Failed;
        r.message = L"Can't find " + m.exe;
        LOG("plugins: %s: %ls", m.id.c_str(), r.message.c_str());
        return;
    }
    std::wstring cmd = L"\"" + exe + L"\"";
    for (const auto& a : m.args) cmd += L" \"" + a + L"\"";
    cmd += L" --pvrbo-protocol 1 --pvrbo-plugin " + fromUtf8(m.id);

    // Environment: ours plus the plugin's variables.
    std::wstring env;
    if (wchar_t* block = GetEnvironmentStringsW()) {
        for (const wchar_t* p = block; *p; p += wcslen(p) + 1) env.append(p).push_back(L'\0');
        FreeEnvironmentStringsW(block);
    }
    const std::wstring vars[] = {L"PVRBO_PROTOCOL=1", L"PVRBO_PLUGIN_ID=" + fromUtf8(m.id),
                                 L"PVRBO_SECTION_PREFIX=Local\\PVRBetterOverlay.Plugin." + fromUtf8(m.id) + L".",
                                 L"PVRBO_SETTINGS_FILE=" + settingsFile(m.id)};
    for (const std::wstring& v : vars) {
        env.append(v).push_back(L'\0');
    }
    env.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, env.data(), m.folder.c_str(), &si,
                        &pi)) {
        r.status = Status::Failed;
        r.message = L"Can't start it (error " + std::to_wstring(GetLastError()) + L")";
        LOG("plugins: %s: %ls", m.id.c_str(), r.message.c_str());
        return;
    }
    if (m_job) AssignProcessToJobObject(m_job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    r.process = pi.hProcess;
    r.status = Status::Running;
    r.message.clear();
    LOG("plugins: %s started (pid %lu): %ls", m.id.c_str(), pi.dwProcessId, cmd.c_str());
}

void PluginHost::stop(Running& r) {
    if (r.process) {
        TerminateProcess(r.process, 0);
        WaitForSingleObject(r.process, 2000);
        CloseHandle(r.process);
        r.process = nullptr;
    }
    closeSections(r);
}

void PluginHost::tick(double now) {
    for (auto& [id, r] : m_running) {
        if (!r.enabled) continue;
        if (r.process && WaitForSingleObject(r.process, 0) == WAIT_OBJECT_0) {
            DWORD code = 0;
            GetExitCodeProcess(r.process, &code);
            CloseHandle(r.process);
            r.process = nullptr;
            ++r.failures;
            LOG("plugins: %s exited (code %lu, %d time(s))", id.c_str(), code, r.failures);
            if (r.failures >= kMaxFailures) {
                r.status = Status::Failed;
                r.message = L"Stopped " + std::to_wstring(r.failures) + L" times; switch it off and on to retry";
            } else {
                r.status = Status::Crashed;
                r.retryAt = now + 2.0 * r.failures;
            }
        }
        if (r.status == Status::Crashed && now >= r.retryAt) {
            if (const PluginManifest* m = find(id)) start(*m, r);
        }
    }
}

void PluginHost::setFlags(const std::string& pluginId, const std::string& widgetId, uint32_t flags) {
    const auto it = m_running.find(pluginId);
    if (it == m_running.end()) return;
    const auto s = it->second.sections.find(widgetId);
    if (s == it->second.sections.end()) return;
    static_cast<PvrboFrameHeader*>(s->second.view)->host_flags = flags;
}

bool PluginHost::takeFrame(const std::string& pluginId, const std::string& widgetId, uint32_t& seq,
                           std::vector<uint8_t>& pixels) {
    const auto it = m_running.find(pluginId);
    if (it == m_running.end()) return false;
    const auto s = it->second.sections.find(widgetId);
    if (s == it->second.sections.end()) return false;
    auto* h = static_cast<PvrboFrameHeader*>(s->second.view);
    const uint32_t before = h->frame_seq;
    if ((before & 1) || before == seq) return false;
    MemoryBarrier();
    const size_t bytes = s->second.size - sizeof(PvrboFrameHeader);
    pixels.resize(bytes);
    std::memcpy(pixels.data(), reinterpret_cast<const uint8_t*>(h) + sizeof(PvrboFrameHeader), bytes);
    MemoryBarrier();
    if (h->frame_seq != before) return false;  // written meanwhile: next time
    seq = before;
    return true;
}

std::string PluginHost::install(const std::wstring& source, const std::wstring& pluginsDir, std::wstring& error) {
    CreateDirectoryW(pluginsDir.c_str(), nullptr);
    std::wstring folder;
    std::wstring temp;
    if (isDir(source)) {
        folder = manifestFolder(source);
    } else {
        // Windows 10+ ships bsdtar, which unpacks zips and refuses paths that climb out of the target.
        temp = tempFolder();
        const int code = runAndWait(systemExe(L"tar.exe"), L"tar.exe -xf \"" + source + L"\" -C \"" + temp + L"\"");
        if (code != 0) {
            deleteTree(temp);
            error = L"Couldn't unpack " + source;
            return {};
        }
        folder = manifestFolder(temp);
    }
    if (folder.empty()) {
        if (!temp.empty()) deleteTree(temp);
        error = L"No plugin.json in " + source;
        return {};
    }
    PluginManifest m;
    if (!parseManifest(readTextFile(folder + L"\\plugin.json"), m, error)) {
        if (!temp.empty()) deleteTree(temp);
        return {};
    }
    const std::wstring target = pluginsDir + L"\\" + fromUtf8(m.id);
    if (auto it = m_running.find(m.id); it != m_running.end()) stop(it->second);
    if (isDir(target)) deleteTree(target);
    const bool ok = copyTree(folder, target);
    if (!temp.empty()) deleteTree(temp);
    if (!ok) {
        error = L"Couldn't copy the plugin to " + target;
        return {};
    }
    LOG("plugins: installed %s from %ls", m.id.c_str(), source.c_str());
    return m.id;
}

bool PluginHost::remove(const std::string& id, std::wstring& error) {
    const PluginManifest* m = find(id);
    if (!m) {
        error = L"Not installed";
        return false;
    }
    if (auto it = m_running.find(id); it != m_running.end()) {
        stop(it->second);
        m_running.erase(it);
    }
    const std::wstring folder = m->folder;
    if (!deleteTree(folder)) {
        error = L"Couldn't delete " + folder;
        return false;
    }
    m_manifests.erase(std::remove_if(m_manifests.begin(), m_manifests.end(), [&](const auto& x) { return x.id == id; }),
                      m_manifests.end());
    LOG("plugins: removed %s", id.c_str());
    return true;
}

std::vector<std::wstring> PluginHost::importCandidates() {
    std::vector<std::wstring> out;
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &path))) return out;
    const std::wstring downloads = path;
    CoTaskMemFree(path);
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((downloads + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        const std::wstring full = downloads + L"\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!manifestFolder(full).empty()) out.push_back(full);
        } else if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".zip") == 0 && zipHasManifest(full)) {
            out.push_back(full);
        }
    } while (FindNextFileW(h, &fd) && out.size() < 40);
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace pd::widgets
