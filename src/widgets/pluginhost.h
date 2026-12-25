#pragma once

// External plugins: programs in %LOCALAPPDATA%\PVRBetterOverlay\plugins\<folder>\ with a plugin.json, that
// draw widgets into shared memory (sdk/include/pvrbo_plugin.h, docs/plugins.md). The host starts the enabled
// ones in a job object (so they never outlive the overlay), restarts one that crashes a few times, reads
// their frames, and installs / removes them.

#include <windows.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "widgets/widget.h"

namespace pd::widgets {

struct PluginManifest {
    std::string id;                 // [a-z0-9._-]
    std::wstring name, version, author, description;
    std::wstring exe;               // relative to the plugin folder, or a program on PATH (pythonw.exe)
    std::vector<std::wstring> args;
    std::vector<WidgetInfo> widgets;
    std::vector<OptionDef> settings;  // the plugin's own settings, shown in its Settings tab
    std::vector<ShortcutDef> shortcuts;  // what the user can bind a key or button to, in its Shortcuts tab
    std::wstring folder;            // full path
};

// Reads and checks a plugin.json. On failure `error` says why.
bool parseManifest(const std::string& json, PluginManifest& out, std::wstring& error);

class PluginHost {
public:
    enum class Status { Off, Starting, Running, Crashed, Failed };

    PluginHost();
    ~PluginHost();

    // Looks for plugins (again). Running ones keep running if they're still there.
    void scan(const std::wstring& pluginsDir);
    // Where the settings files are (PVRBO_SETTINGS_FILE = <dir>\<plugin id>.json).
    void setSettingsDir(const std::wstring& dir) { m_settingsDir = dir; }
    std::wstring settingsFile(const std::string& id) const;
    // The settings file was rewritten: tell the plugin (settings_seq in each of its sections).
    void settingsChanged(const std::string& id);
    // A shortcut of the plugin (its place in plugin.json) was pressed: tell it (shortcut_presses in each section).
    void shortcutPressed(const std::string& id, size_t index);
    const std::vector<PluginManifest>& plugins() const { return m_manifests; }
    const PluginManifest* find(const std::string& id) const;

    void setEnabled(const std::string& id, bool enabled);
    Status status(const std::string& id) const;
    std::wstring statusText(const std::string& id) const;

    // Restarts crashed plugins (with a growing delay, three tries), call every frame or so.
    void tick(double now);

    // What the overlay tells a widget (PVRBO_* flags).
    void setFlags(const std::string& pluginId, const std::string& widgetId, uint32_t flags);
    // A new complete frame of a widget since `seq`, copied into `pixels` (width * height * 4). False if none.
    bool takeFrame(const std::string& pluginId, const std::string& widgetId, uint32_t& seq, std::vector<uint8_t>& pixels);

    // Installs a plugin from a folder or a .zip into the plugins folder (replacing an older copy of the same
    // id). Returns its id, or empty with `error` set.
    std::string install(const std::wstring& source, const std::wstring& pluginsDir, std::wstring& error);
    bool remove(const std::string& id, std::wstring& error);

    // Folders and .zip files in the user's Downloads that contain a plugin.json, for the Import list.
    static std::vector<std::wstring> importCandidates();

private:
    struct Section {
        HANDLE mapping = nullptr;
        void* view = nullptr;
        size_t size = 0;
    };
    struct Running {
        HANDLE process = nullptr;
        std::map<std::string, Section> sections;  // widget id -> shared memory
        Status status = Status::Off;
        int failures = 0;
        double retryAt = 0;
        std::wstring message;
        bool enabled = false;
    };

    void start(const PluginManifest& m, Running& r);
    void stop(Running& r);
    void createSections(const PluginManifest& m, Running& r);
    void closeSections(Running& r);

    std::vector<PluginManifest> m_manifests;
    std::wstring m_settingsDir;
    std::map<std::string, Running> m_running;
    HANDLE m_job = nullptr;
};

}  // namespace pd::widgets
