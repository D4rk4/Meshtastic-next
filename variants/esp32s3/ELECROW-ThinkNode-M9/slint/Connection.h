#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace flipctl
{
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
