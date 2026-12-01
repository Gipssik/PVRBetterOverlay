#include "audio.h"

#include <windows.h>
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
        winrt::com_ptr<IPropertyStore> props;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, props.put()))) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) d.name = pv.pwszVal;
            PropVariantClear(&pv);
        }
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

}  // namespace pd
