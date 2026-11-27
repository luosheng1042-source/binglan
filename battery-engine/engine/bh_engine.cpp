// BatteryEngine.dll — BatteryHub's polling engine as a library for the BingLan fusion build.
//
// C ABI surface (everything else stays inside):
//   const char* BhPollJson();   // one full poll, returns the same JSON document as `BatteryHub --json`
//                               // (source "dll"). Pointer is owned by the DLL and stays valid until the
//                               // next BhPollJson call; the caller must copy it before calling again.
//   const char* BhExtrasJson(); // per-device history estimates for the last poll's devices:
//                               // {"devices":[{"key":...,"estimate":...,"timeToEmpty":...}]}
//   void        BhShutdown();   // release background driver sessions before the host exits
//
// Stateful semantics mirrored from BatteryHub's main.cpp so numbers match the standalone app:
//   - lastPct: last live percentage per device key, kept while the device sleeps / stops answering
//     (main.cpp OnResults: `if (s.percent >= 0) e.lastPct = s.percent;` + ToStatus()).
//   - SmoothCharging: while charging, a reading never drops below the last non-charging reading
//     (12 h window) — some devices (e.g. Logitech G502 X) restart their charge estimate when a
//     cable goes in. Copied verbatim from main.cpp.
//   - History: battery_history::Observe under main.cpp's exact conditions (connected, awake,
//     percent known), so the shared battery_history.tsv keeps recording after the tray app is
//     retired; estimates are served through BhExtrasJson.
//   - Aliases: the user's DeviceAliases registry value (HKCU\Software\WirelessBattery) is applied
//     to display names exactly like main.cpp's LoadAliases + DisplayName (presentation only).
// Alerts stay on the BingLan side (tray balloons); charge-limit tracking stays out (it only fed
// the tray UI's own notices, which the fusion re-implements host-side).
#include <windows.h>

#include "../src/battery_history.h"
#include "../src/device_aliases.h"
#include "../src/devices.h"
#include "../src/status_json.h"

#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {

// --- SmoothCharging, verbatim from main.cpp (state keyed by device name) ---
struct IdleReading { int pct; ULONGLONG at; };
std::map<std::wstring, IdleReading> g_idlePct;
constexpr ULONGLONG kIdlePctMaxAgeMs = 12ull * 60 * 60 * 1000;

void SmoothCharging(DeviceStatus& s) {
    if (s.percent < 0 || s.name.empty() || s.name.find(L"wireless device") != std::wstring::npos) return;
    ULONGLONG now = GetTickCount64();
    if (!s.charging) {
        g_idlePct[s.name] = { s.percent, now };
        return;
    }
    auto it = g_idlePct.find(s.name);
    if (it == g_idlePct.end() || now - it->second.at > kIdlePctMaxAgeMs) return;
    if (s.percent < it->second.pct) {
        s.percent = it->second.pct;
        s.levelText.clear();
    } else {
        g_idlePct.erase(it);  // caught up: the device's own reading is trusted again
    }
}

// --- Aliases, mirroring main.cpp's LoadAliases (same key, same value, same codec) ---
aliases::AliasMap LoadAliases() {
    aliases::AliasMap map;
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\WirelessBattery", L"DeviceAliases",
                     RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
        return map;
    if (size < 2 * sizeof(wchar_t) || size > 128 * 1024 || size % sizeof(wchar_t)) return map;
    std::vector<wchar_t> data(size / sizeof(wchar_t), 0);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\WirelessBattery", L"DeviceAliases",
                     RRF_RT_REG_MULTI_SZ, nullptr, data.data(), &size) == ERROR_SUCCESS)
        map = aliases::Decode(data.data(), size / sizeof(wchar_t));
    return map;
}

// --- lastPct cache, mirroring TrayEntry::lastPct in main.cpp ---
std::map<std::wstring, int> g_lastPct;

std::mutex g_pollMutex;
std::string g_lastJson;
std::string g_lastExtrasJson;
std::vector<std::wstring> g_lastKeys;
std::once_flag g_initOnce;

void EnsureInitialized() {
    std::call_once(g_initOnce, [] { battery_history::Initialize(false); });
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::string JsonEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c;
                }
        }
    }
    return out;
}

}  // namespace

extern "C" __declspec(dllexport) const char* BhPollJson() {
    std::lock_guard<std::mutex> lock(g_pollMutex);
    EnsureInitialized();
    const aliases::AliasMap aliasMap = LoadAliases();
    std::vector<DeviceStatus> raw = PollAllDevices();
    std::vector<StatusDevice> devs;
    devs.reserve(raw.size());
    g_lastKeys.clear();
    for (auto& s : raw) {
        if (s.unsupported) continue;  // main.cpp lists those in its menu only, never in the JSON
        SmoothCharging(s);
        if (s.percent >= 0) g_lastPct[s.key] = s.percent;
        if (s.connected && !s.asleep && s.percent >= 0)
            battery_history::Observe(s.key, s.percent, s.charging);
        StatusDevice d;
        d.key = s.key;
        d.name = aliases::DisplayName(aliasMap, s.key, s.name);
        d.via = s.via;
        d.detail = s.detail;
        d.levelText = s.levelText;
        d.kind = s.kind;
        d.percent = s.percent;
        auto it = g_lastPct.find(s.key);
        d.lastPct = it != g_lastPct.end() ? it->second : -1;
        d.millivolts = s.millivolts;
        d.charging = s.charging;
        d.asleep = s.asleep;
        d.connected = s.connected;
        g_lastKeys.push_back(s.key);
        devs.push_back(std::move(d));
    }
    g_lastJson = BuildStatusJson(devs, "dll", 20, IsoTimestampNow());
    return g_lastJson.c_str();
}

extern "C" __declspec(dllexport) const char* BhExtrasJson() {
    std::lock_guard<std::mutex> lock(g_pollMutex);
    EnsureInitialized();
    std::string out = "{\"devices\":[";
    bool first = true;
    for (const auto& key : g_lastKeys) {
        if (!first) out += ',';
        first = false;
        out += "{\"key\":\"" + JsonEscape(WideToUtf8(key)) + "\",\"estimate\":\"" +
               JsonEscape(WideToUtf8(battery_history::EstimatedRuntimeText(key))) +
               "\",\"timeToEmpty\":\"" +
               JsonEscape(WideToUtf8(battery_history::TimeToEmpty(key))) + "\"}";
    }
    out += "]}";
    g_lastExtrasJson = std::move(out);
    return g_lastExtrasJson.c_str();
}

extern "C" __declspec(dllexport) const char* BhDumpHid() {
    // The `--dump` equivalent: HID collection diagnostics as one UTF-8 document.
    std::lock_guard<std::mutex> lock(g_pollMutex);
    EnsureInitialized();
    static std::string dump;
    dump = WideToUtf8(DumpHidCollections());
    return dump.c_str();
}

extern "C" __declspec(dllexport) void BhShutdown() {
    std::lock_guard<std::mutex> lock(g_pollMutex);
    ShutdownDevices();
}
