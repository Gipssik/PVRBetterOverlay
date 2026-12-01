#pragma once

// Windows default audio devices: list outputs/inputs and switch the defaults (Console, Multimedia and
// Communications roles together, like the Sound control panel's "Set as default device" + "default
// communication device"). Switching uses IPolicyConfig, the undocumented COM interface the Sound control
// panel itself uses; Windows has no public API to set defaults.

#include <array>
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

}  // namespace pd
