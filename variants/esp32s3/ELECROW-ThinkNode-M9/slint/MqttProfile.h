#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace flipctl
{
struct MqttProfile {
    std::string host, user, root;
    uint16_t port = 0;
    bool enabled = false, tls = false, encryption = true, json = false, proxy = false, report = false, location = false;
    uint32_t interval = 0;
    unsigned precision = 0;
    bool hasPassword = false;
    bool useDefaultAccount = false;
    bool operator==(const MqttProfile &) const = default;
};

struct ChannelRoute {
    bool uplink = false, downlink = false;
    unsigned precision = 0;
    uint32_t revision = 0;
    bool operator==(const ChannelRoute &) const = default;
};

namespace mqtt_profile
{
constexpr uint32_t minInterval = 3600, maxInterval = 2147483;
constexpr size_t addressBytes = 63, userBytes = 63, passwordBytes = 31, rootBytes = 31;
constexpr std::string_view defaultHost = "mqtt.meshtastic.org";

enum class Error {
    None,
    Host,
    AddressLength,
    User,
    Password,
    Root,
    Interval,
    Precision,
    JsonUnsupported,
    PasswordChoice,
    CredentialsNeedHost,
    ProxyRequired,
    TlsUnsupported
};

inline bool text(std::string_view value, size_t maxBytes)
{
    if (value.size() > maxBytes)
        return false;
    for (size_t i = 0; i < value.size();) {
        const auto first = uint8_t(value[i++]);
        if (first < 0x80) {
            if (first < 0x20 || first == 0x7f)
                return false;
            continue;
        }
        if (first < 0xc2 || first > 0xf4)
            return false;
        const unsigned n = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (i + n > value.size() || (first == 0xe0 && uint8_t(value[i]) < 0xa0) || (first == 0xed && uint8_t(value[i]) >= 0xa0) ||
            (first == 0xf0 && uint8_t(value[i]) < 0x90) || (first == 0xf4 && uint8_t(value[i]) >= 0x90))
            return false;
        for (unsigned j = 0; j < n; ++j)
            if ((uint8_t(value[i++]) & 0xc0) != 0x80)
                return false;
    }
    return true;
}

inline bool host(std::string_view value)
{
    for (const unsigned char c : value)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'))
            return false;
    return true;
}

inline bool sameHost(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    auto lower = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
    for (size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i]))
            return false;
    return true;
}

inline uint16_t effectivePort(const MqttProfile &p)
{
    return p.port ? p.port : p.tls ? 8883 : 1883;
}

inline std::string address(const MqttProfile &p, std::string_view builtIn = defaultHost)
{
    std::string result = p.host.empty() && p.port ? std::string(builtIn) : p.host;
    if (p.port)
        result += ":" + std::to_string(p.port);
    return result;
}

inline bool splitAddress(std::string_view value, std::string &hostname, uint16_t &port)
{
    const auto colon = value.find(':');
    const auto hostPart = value.substr(0, colon);
    if (!host(hostPart) || (colon != value.npos && (colon == 0 || colon + 1 == value.size())))
        return false;
    uint32_t number = 0;
    if (colon != value.npos) {
        for (size_t i = colon + 1; i < value.size(); ++i) {
            const char c = value[i];
            if (c < '0' || c > '9')
                return false;
            const unsigned digit = unsigned(c - '0');
            if (number > (65535U - digit) / 10)
                return false;
            number = number * 10 + digit;
        }
        if (!number)
            return false;
    }
    if (hostPart.empty())
        hostname.clear();
    else
        hostname.assign(hostPart.data(), hostPart.size());
    port = uint16_t(number);
    return true;
}

inline unsigned precisionLimit(bool active, bool publicKey, bool eventChannel)
{
    return !active || eventChannel ? 0 : publicKey ? 15 : 32;
}

inline bool validRoute(const ChannelRoute &route, bool active, bool publicKey, bool eventChannel)
{
    return active && route.precision <= precisionLimit(active, publicKey, eventChannel);
}
} // namespace mqtt_profile

inline bool mqttNeedsPasswordChoice(const MqttProfile &before, const MqttProfile &draft,
                                    std::string_view builtIn = mqtt_profile::defaultHost)
{
    if (!before.hasPassword)
        return false;
    const auto oldHost = before.host.empty() ? builtIn : std::string_view(before.host);
    const auto newHost = draft.host.empty() ? builtIn : std::string_view(draft.host);
    return !mqtt_profile::sameHost(oldHost, newHost) ||
           mqtt_profile::effectivePort(before) != mqtt_profile::effectivePort(draft) ||
           (before.host.empty() && !before.port) != (draft.host.empty() && !draft.port) || before.proxy != draft.proxy ||
           before.tls != draft.tls;
}

namespace mqtt_profile
{
inline Error validate(const MqttProfile &p, const MqttProfile &before, std::string_view password, bool clearPassword,
                      std::string_view builtIn = defaultHost, bool networking = true, bool tlsAvailable = true)
{
    if (!host(p.host))
        return Error::Host;
    if (address(p, builtIn).size() > addressBytes)
        return Error::AddressLength;
    if (!text(p.user, userBytes))
        return Error::User;
    if (!text(password, passwordBytes) || (clearPassword && !password.empty()))
        return Error::Password;
    if (!text(p.root, rootBytes) || p.root.find_first_of("+#") != std::string::npos)
        return Error::Root;
    if (p.interval && (p.interval < minInterval || p.interval > maxInterval))
        return Error::Interval;
    if (p.precision && (p.precision < 12 || p.precision > 15))
        return Error::Precision;
    if (p.json && !before.json)
        return Error::JsonUnsupported;
    if (p.enabled && !p.proxy && !networking)
        return Error::ProxyRequired;
    if (p.enabled && !p.proxy && p.tls && !tlsAvailable)
        return Error::TlsUnsupported;
    if ((p.host.empty() || sameHost(p.host, builtIn)) && p.port && p.port != 1883 && p.port != 8883)
        return Error::Host;
    if (p.useDefaultAccount && (!sameHost(p.host, builtIn) || !password.empty() || clearPassword || p.proxy))
        return Error::PasswordChoice;
    if (!p.useDefaultAccount && mqttNeedsPasswordChoice(before, p, builtIn) && password.empty() && !clearPassword)
        return Error::PasswordChoice;
    if (p.host.empty() && !p.port && (p.user != before.user || !password.empty()) && !p.proxy)
        return Error::CredentialsNeedHost;
    return Error::None;
}
} // namespace mqtt_profile
} // namespace flipctl
