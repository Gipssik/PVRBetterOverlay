#pragma once

// Windows default audio devices: list outputs/inputs and switch the defaults (Console, Multimedia and
// Communications roles together, like the Sound control panel's "Set as default device" + "default
// communication device"). Switching uses IPolicyConfig, the undocumented COM interface the Sound control
// panel itself uses; Windows has no public API to set defaults.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace pd {

struct AudioDevice {
    std::wstring id;
    std::wstring name;
};

// Default device ids for the three roles (eConsole, eMultimedia, eCommunications) of each direction.
struct AudioDefaults {
    std::array<std::wstring, 3> output;
    std::array<std::wstring, 3> input;
    bool empty() const { return output[0].empty() && input[0].empty(); }
    bool operator==(const AudioDefaults&) const = default;
};

class AudioDevices {
public:
    // Re-reads device lists and defaults. Cheap enough to call every couple of seconds while visible.
    void refresh();

    const std::vector<AudioDevice>& outputs() const { return m_outputs; }
    const std::vector<AudioDevice>& inputs() const { return m_inputs; }
    const AudioDefaults& defaults() const { return m_defaults; }
    std::wstring nameOf(const std::wstring& id) const;

    // Makes `id` the default for all three roles of its direction.
    bool setDefault(bool output, const std::wstring& id);
    // Puts back a previously captured set of defaults (devices that are gone are skipped).
    bool restore(const AudioDefaults& previous);

private:
    std::vector<AudioDevice> m_outputs, m_inputs;
    AudioDefaults m_defaults;
};

// The headset's own speaker volume, like Pimax's overlay: the master volume of the playback device the
// PVR runtime reports for the headset (DisplayPort audio, or AirLink's), whichever device Windows uses
// as default. Without a reported device it falls back to the Windows default output.
class HeadsetVolume {
public:
    HeadsetVolume();
    ~HeadsetVolume();

    // Re-reads the volume; `deviceId` is the runtime's playback device id (empty = default output).
    // Cheap while the device stays the same.
    void refresh(const std::wstring& deviceId);

    bool valid() const { return m_valid; }
    float level() const { return m_level; }  // 0..1, as Windows' volume slider shows it
    bool muted() const { return m_muted; }
    const std::wstring& deviceName() const { return m_name; }
    bool isDefaultFallback() const { return m_fallback; }

    void setLevel(float level);
    void setMuted(bool muted);

    // Changes made by anything but us (the headset's volume buttons through the runtime, Windows' flyout, keys),
    // as Windows reports them: a count that goes up, and the volume after the last change.
    uint64_t externalChanges() const;
    float notifiedLevel() const;
    bool notifiedMuted() const;

private:
    struct Impl;
    Impl* m_impl;
    std::wstring m_requested;  // device id asked for last
    std::wstring m_name;
    bool m_valid = false, m_fallback = false, m_muted = false;
    float m_level = 0;
};

}  // namespace pd
