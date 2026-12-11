#include "sim/lmurest.h"

#include <windows.h>
#include <winhttp.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <chrono>
#include <cmath>

#include "log.h"
#include "sim/simdata.h"

namespace pd::sim {

namespace {
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

constexpr const wchar_t* kPath = L"/rest/garage/UIScreen/RepairAndRefuel";
constexpr INTERNET_PORT kPort = 6397;

struct Handle {
    HINTERNET h = nullptr;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
};

float fraction(double v) { return std::isfinite(v) ? static_cast<float>(std::clamp(v, 0.0, 1.0)) : -1.0f; }

// One GET; empty on any failure. Short timeouts: it's the game's own machine.
std::string get(HINTERNET session, const wchar_t* host) {
    Handle connection{WinHttpConnect(session, host, kPort, 0)};
    if (!connection.h) return {};
    Handle request{WinHttpOpenRequest(connection.h, L"GET", kPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0)};
    if (!request.h) return {};
    WinHttpAddRequestHeaders(request.h, L"Accept: application/json", static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        return {};
    }
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                        &size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) return {};
    std::string body;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.h, &available) || available == 0) break;
        const size_t at = body.size();
        body.resize(at + available);
        DWORD read = 0;
        if (!WinHttpReadData(request.h, body.data() + at, available, &read)) return {};
        body.resize(at + read);
        if (body.size() > 4 * 1024 * 1024) return {};
    }
    return body;
}
}  // namespace

bool parseRepairAndRefuel(const std::string& json, RestDamage& out) {
    out = RestDamage{};
    try {
        JsonObject root;
        if (!JsonObject::TryParse(winrt::to_hstring(json), root)) return false;
        if (!root.HasKey(L"wearables") || root.GetNamedValue(L"wearables").ValueType() != JsonValueType::Object) return false;
        const JsonObject wear = root.GetNamedObject(L"wearables");
        if (wear.HasKey(L"body") && wear.GetNamedValue(L"body").ValueType() == JsonValueType::Object) {
            const JsonObject body = wear.GetNamedObject(L"body");
            if (body.HasKey(L"aero") && body.GetNamedValue(L"aero").ValueType() == JsonValueType::Number) {
                out.aero = fraction(body.GetNamedNumber(L"aero"));
            }
        }
        if (wear.HasKey(L"suspension") && wear.GetNamedValue(L"suspension").ValueType() == JsonValueType::Array) {
            const auto list = wear.GetNamedArray(L"suspension");
            for (uint32_t i = 0; i < std::min<uint32_t>(4, list.Size()); ++i) {
                if (list.GetAt(i).ValueType() == JsonValueType::Number) out.suspension[i] = fraction(list.GetAt(i).GetNumber());
            }
        }
        out.valid = out.aero >= 0 || out.suspension[0] >= 0;
        return out.valid;
    } catch (...) {
        return false;
    }
}

LmuRest::LmuRest() {
    m_thread = std::thread([this] { run(); });
}

LmuRest::~LmuRest() {
    m_quit = true;
    if (m_thread.joinable()) m_thread.join();
}

RestDamage LmuRest::damage() const {
    std::lock_guard lock(m_mutex);
    return m_damage;
}

void LmuRest::run() {
    SetThreadDescription(GetCurrentThread(), L"lmu rest");
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {
    }
    Handle session{WinHttpOpen(L"PVRBetterOverlay", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (session.h) WinHttpSetTimeouts(session.h, 500, 500, 800, 1500);
    bool reported = false;
    int failures = 0;
    while (!m_quit) {
        // Once a second while driving; backs off to every 10 s while the server doesn't answer.
        const int waitMs = !m_active ? 250 : failures >= 3 ? 10000 : 1000;
        for (int slept = 0; slept < waitMs && !m_quit; slept += 50) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (m_quit || !m_active || !session.h) continue;
        std::string body = get(session.h, L"127.0.0.1");
        if (body.empty()) body = get(session.h, L"localhost");
        RestDamage d;
        if (!body.empty() && parseRepairAndRefuel(body, d)) {
            d.at = steadySeconds();
            std::lock_guard lock(m_mutex);
            m_damage = d;
            failures = 0;
            if (!reported) LOG("sim: LMU REST damage available (aero %.2f)", d.aero);
            reported = true;
        } else {
            ++failures;
            if (failures == 3) LOG("sim: LMU REST (port %d) not answering; aero / suspension damage unknown", kPort);
        }
    }
}

}  // namespace pd::sim
