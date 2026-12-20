#pragma once
#include "RadioSettings.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace flipctl
{
struct WifiProfile {
    enum class Method : uint8_t { Open, Peap, TtlsMschapv2, TtlsPap, TtlsChap, TtlsMschap, Personal };
    enum class Ca : uint8_t { Builtin, Stored, Import };
    std::string ssid, username, identity, domain;
    bool hasPassword = false;
    Method method = Method::Open;
    Ca ca = Ca::Builtin;
    bool ignoreServerCertificate = false;
    bool operator==(const WifiProfile &) const = default;
};
struct WifiAccessPoint {
    std::string ssid;
    WifiProfile::Method method = WifiProfile::Method::Open;
    int rssi = 0;
};
struct WifiScanResult {
    enum class State { Running, Ready, Failed };
    State state = State::Failed;
    std::vector<WifiAccessPoint> networks;
};

namespace wifi_profile
{
constexpr size_t ssidBytes = 32, usernameBytes = 48, identityBytes = 32, domainBytes = 63, passwordBytes = 64;
enum class Error { None, Method, Ca, Ssid, Username, Identity, Domain, Password, PasswordRequired, ActiveStoredCa };

inline bool enterprise(WifiProfile::Method method)
{
    return method >= WifiProfile::Method::Peap && method <= WifiProfile::Method::TtlsMschap;
}

inline bool domain(std::string_view value)
{
    if (value.empty() || value.size() > domainBytes)
        return false;
    size_t label = 0;
    for (size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (c == '.') {
            if (!label || value[i - 1] == '-')
                return false;
            label = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-') || (!label && c == '-'))
                return false;
            ++label;
        }
    }
    return label && value.back() != '-';
}

inline bool needsPassword(const WifiProfile &draft, const WifiProfile &before)
{
    return !before.hasPassword || draft.ssid != before.ssid || draft.method != before.method ||
           (enterprise(draft.method) &&
            (draft.ca == WifiProfile::Ca::Import || draft.ca != before.ca || draft.username != before.username ||
             draft.identity != before.identity || draft.domain != before.domain));
}

inline Error validate(const WifiProfile &draft, const WifiProfile &before, std::string_view password)
{
    using Profile = WifiProfile;
    if (draft.method > Profile::Method::Personal)
        return Error::Method;
    if (!radio_settings::text(draft.ssid, ssidBytes))
        return Error::Ssid;
    if (draft.method == Profile::Method::Open)
        return Error::None;
    if (draft.method == Profile::Method::Personal && !password.empty() &&
        (password == "Open" || !radio_settings::wifiPassword(password)))
        return Error::Password;
    if (enterprise(draft.method)) {
        if (draft.ca > Profile::Ca::Import)
            return Error::Ca;
        if (enterprise(before.method) && before.ca == Profile::Ca::Stored && draft.ca == Profile::Ca::Import)
            return Error::ActiveStoredCa;
        if (!radio_settings::text(draft.username, usernameBytes))
            return Error::Username;
        if (!radio_settings::text(draft.identity, identityBytes, true))
            return Error::Identity;
        if ((!draft.ignoreServerCertificate && !domain(draft.domain)) ||
            (draft.ignoreServerCertificate && !draft.domain.empty() && !domain(draft.domain)))
            return Error::Domain;
        if (!radio_settings::text(password, passwordBytes, true))
            return Error::Password;
    }
    if (password.empty() && needsPassword(draft, before))
        return Error::PasswordRequired;
    return Error::None;
}
} // namespace wifi_profile

struct IPv4 {
    bool manual = false;
    // ESP32 IPAddress packs the first dotted octet into the low byte.
    std::array<uint32_t, 4> values{};
    static std::string print(uint32_t ip)
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", unsigned(ip & 255), unsigned((ip >> 8) & 255), unsigned((ip >> 16) & 255),
                      unsigned(ip >> 24));
        return buf;
    }
    static bool parse(std::string_view s, uint32_t &out)
    {
        uint32_t result = 0;
        size_t pos = 0;
        for (unsigned field = 0; field < 4; ++field) {
            unsigned part = 0;
            const auto first = pos;
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
                part = part * 10 + unsigned(s[pos++] - '0');
                if (part > 255 || pos - first > 3)
                    return false;
            }
            if (first == pos || (field != 3 && (pos == s.size() || s[pos++] != '.')))
                return false;
            result |= uint32_t(part) << (field * 8);
        }
        if (pos != s.size())
            return false;
        out = result;
        return true;
    }
    bool valid() const
    {
        if (!manual)
            return true;
        const auto [ip, mask, router, dns] = values;
        const uint32_t host = ~__builtin_bswap32(mask);
        if (!mask || host < 3 || (host & (host + 1)) || ip == router || ((ip ^ router) & mask))
            return false;
        auto unicast = [](uint32_t a) { return (a & 255) > 0 && (a & 255) != 127 && (a & 255) < 224; };
        auto local = [&](uint32_t a) { return (a & ~mask) && (a & ~mask) != ~mask && unicast(a); };
        return local(ip) && local(router) && unicast(dns);
    }
};
struct Connection {
    bool enabled = false, wifi = false, mqtt = false, ble = false, mqttEnabled = false, bleEnabled = false;
    int rssi = 0;
    unsigned channel = 0;
    std::string ssid;
    IPv4 ip;
    unsigned strength() const { return wifi ? unsigned(std::clamp(rssi, -100, -50) + 100) * 2 : 0; }
};
} // namespace flipctl
