#include "audio.h"

#include <windows.h>
#include <atomic>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <propkeydef.h>
#include <propvarutil.h>
#include <functiondiscoverykeys_devpkey.h>

#include <winrt/base.h>

#include "log.h"

namespace pd {

namespace {
// Undocumented; only the vtable order matters and only SetDefaultEndpoint is called.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, void*, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, INT64*, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR deviceId, ERole role) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
constexpr CLSID kPolicyConfigClient = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
constexpr ERole kRoles[3] = {eConsole, eMultimedia, eCommunications};

winrt::com_ptr<IMMDeviceEnumerator> enumerator() {
    winrt::com_ptr<IMMDeviceEnumerator> e;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(e.put()));
    return e;
}

std::wstring deviceId(IMMDevice* device) {
    LPWSTR id = nullptr;
    std::wstring out;
    if (device && SUCCEEDED(device->GetId(&id))) out = id;
    CoTaskMemFree(id);
    return out;
}

std::wstring friendlyName(IMMDevice* device) {
    std::wstring name;
    winrt::com_ptr<IPropertyStore> props;
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, props.put()))) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) name = pv.pwszVal;
        PropVariantClear(&pv);
    }
    return name;
}

std::vector<AudioDevice> list(IMMDeviceEnumerator* e, EDataFlow flow) {
    std::vector<AudioDevice> out;
    winrt::com_ptr<IMMDeviceCollection> devices;
    if (FAILED(e->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, devices.put()))) return out;
    UINT count = 0;
    devices->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        winrt::com_ptr<IMMDevice> device;
        if (FAILED(devices->Item(i, device.put()))) continue;
        AudioDevice d;
        d.id = deviceId(device.get());
        d.name = friendlyName(device.get());
        if (d.name.empty()) d.name = d.id;
        out.push_back(std::move(d));
    }
    return out;
}
}  // namespace

void AudioDevices::refresh() {
    auto e = enumerator();
    if (!e) return;
    m_outputs = list(e.get(), eRender);
    m_inputs = list(e.get(), eCapture);
    for (int r = 0; r < 3; ++r) {
        winrt::com_ptr<IMMDevice> out, in;
        e->GetDefaultAudioEndpoint(eRender, kRoles[r], out.put());
        e->GetDefaultAudioEndpoint(eCapture, kRoles[r], in.put());
        m_defaults.output[r] = deviceId(out.get());
        m_defaults.input[r] = deviceId(in.get());
    }
}

std::wstring AudioDevices::nameOf(const std::wstring& id) const {
    for (const auto* devices : {&m_outputs, &m_inputs}) {
        for (const auto& d : *devices) {
            if (d.id == id) return d.name;
        }
    }
    return {};
}

bool AudioDevices::setDefault(bool output, const std::wstring& id) {
    winrt::com_ptr<IPolicyConfig> policy;
    HRESULT hr = CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_ALL, __uuidof(IPolicyConfig), policy.put_void());
    if (FAILED(hr)) {
        LOG("audio: IPolicyConfig unavailable (0x%08lx)", hr);
        return false;
    }
    bool ok = true;
    for (const ERole role : kRoles) {
        hr = policy->SetDefaultEndpoint(id.c_str(), role);
        if (FAILED(hr)) {
            LOG("audio: SetDefaultEndpoint role %d failed (0x%08lx)", role, hr);
            ok = false;
        }
    }
    LOG("audio: default %s -> %ls", output ? "output" : "input", nameOf(id).c_str());
    refresh();
    return ok;
}

bool AudioDevices::restore(const AudioDefaults& previous) {
    winrt::com_ptr<IPolicyConfig> policy;
    if (FAILED(CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_ALL, __uuidof(IPolicyConfig), policy.put_void()))) {
        return false;
    }
    refresh();
    auto present = [](const std::vector<AudioDevice>& devices, const std::wstring& id) {
        for (const auto& d : devices) {
            if (d.id == id) return true;
        }
        return false;
    };
    // Roles can differ (e.g. a headset only as communications device), so restore each one.
    for (int r = 0; r < 3; ++r) {
        if (present(m_outputs, previous.output[r])) policy->SetDefaultEndpoint(previous.output[r].c_str(), kRoles[r]);
        if (present(m_inputs, previous.input[r])) policy->SetDefaultEndpoint(previous.input[r].c_str(), kRoles[r]);
    }
    LOG("audio: restored output %ls / input %ls", nameOf(previous.output[0]).c_str(), nameOf(previous.input[0]).c_str());
    refresh();
    return true;
}

namespace {
// Marks the volume changes we make ourselves, so the notifications can tell them from everyone else's.
constexpr GUID kOurChange = {0x6b1f3a52, 0x8d0e, 0x4c47, {0x9a, 0x51, 0x2f, 0x6e, 0x0c, 0x4b, 0x7d, 0x13}};

// Windows calls this on its own thread whenever the endpoint's volume or mute changes.
class VolumeNotify : public IAudioEndpointVolumeCallback {
public:
    std::atomic<float> level{0};
    std::atomic<bool> muted{false};
    std::atomic<uint64_t> external{0};

    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = --m_refs;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioEndpointVolumeCallback)) {
            *out = static_cast<IAudioEndpointVolumeCallback*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) override {
        if (!data) return S_OK;
        level = data->fMasterVolume;
        muted = data->bMuted != FALSE;
        if (!IsEqualGUID(data->guidEventContext, kOurChange)) ++external;
        return S_OK;
    }

private:
    std::atomic<ULONG> m_refs{1};
};
}  // namespace

struct HeadsetVolume::Impl {
    winrt::com_ptr<IAudioEndpointVolume> volume;
    std::wstring id;  // device the volume belongs to
    VolumeNotify* notify = new VolumeNotify;
    bool registered = false;

    void unwatch() {
        if (registered && volume) volume->UnregisterControlChangeNotify(notify);
        registered = false;
    }
    void watch() {
        if (volume && !registered) registered = SUCCEEDED(volume->RegisterControlChangeNotify(notify));
    }
    ~Impl() {
        unwatch();
        notify->Release();
    }
};

HeadsetVolume::HeadsetVolume() : m_impl(new Impl) {}
HeadsetVolume::~HeadsetVolume() { delete m_impl; }

uint64_t HeadsetVolume::externalChanges() const { return m_impl->notify->external.load(); }
float HeadsetVolume::notifiedLevel() const { return m_impl->notify->level.load(); }
bool HeadsetVolume::notifiedMuted() const { return m_impl->notify->muted.load(); }

void HeadsetVolume::refresh(const std::wstring& deviceId) {
    auto e = enumerator();
    if (!e) return;
    // Which device: the runtime's, if Windows knows it and it's active; else the default output.
    winrt::com_ptr<IMMDevice> device;
    bool fallback = false;
    DWORD state = 0;
    if (deviceId.empty() || FAILED(e->GetDevice(deviceId.c_str(), device.put())) || FAILED(device->GetState(&state)) ||
        state != DEVICE_STATE_ACTIVE) {
        device = nullptr;
        fallback = true;
        e->GetDefaultAudioEndpoint(eRender, eConsole, device.put());
    }
    const std::wstring id = pd::deviceId(device.get());
    if (id != m_impl->id || !m_impl->volume) {
        m_impl->unwatch();
        m_impl->volume = nullptr;
        m_impl->id = id;
        m_name.clear();
        if (device) {
            const HRESULT hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, m_impl->volume.put_void());
            if (FAILED(hr)) LOG("audio: headset volume unavailable (0x%08lx)", hr);
            m_impl->watch();
            m_name = friendlyName(device.get());
        }
        if (id != m_requested || fallback != m_fallback) {
            LOG("audio: headset volume controls %ls%s", m_name.empty() ? L"(none)" : m_name.c_str(),
                fallback ? " (the Windows default output; the runtime reports no headset device)" : "");
        }
        m_requested = id;
    }
    m_fallback = fallback;
    m_valid = false;
    if (!m_impl->volume) return;
    float level = 0;
    BOOL muted = FALSE;
    if (FAILED(m_impl->volume->GetMasterVolumeLevelScalar(&level)) || FAILED(m_impl->volume->GetMute(&muted))) {
        m_impl->unwatch();
        m_impl->volume = nullptr;  // device went away; next refresh looks again
        return;
    }
    m_impl->notify->level = level;
    m_impl->notify->muted = muted != FALSE;
    m_level = level;
    m_muted = muted != FALSE;
    m_valid = true;
}

void HeadsetVolume::setLevel(float level) {
    if (!m_impl->volume) return;
    level = level < 0 ? 0 : level > 1 ? 1 : level;
    if (SUCCEEDED(m_impl->volume->SetMasterVolumeLevelScalar(level, &kOurChange))) {
        m_level = level;
        // Turning the volume up unmutes, like the Windows volume flyout.
        if (m_muted && level > 0 && SUCCEEDED(m_impl->volume->SetMute(FALSE, &kOurChange))) m_muted = false;
    }
}

void HeadsetVolume::setMuted(bool muted) {
    if (m_impl->volume && SUCCEEDED(m_impl->volume->SetMute(muted, &kOurChange))) m_muted = muted;
}

}  // namespace pd
