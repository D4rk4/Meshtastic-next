#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace flipctl
{
enum class Pref : uint8_t {
    ShortName,
    LongName,
    Region,
    Preset,
    Slot,
    ChannelName,
    ChannelKey,
    ChannelMute,
    ChannelDelete,
    Wifi,
    SSID,
    Password,
    Mqtt,
    Tx,
    Count
};

namespace radio_settings
{
inline bool text(std::string_view value, size_t maxBytes, bool allowEmpty = false)
{
    if ((!allowEmpty && value.empty()) || value.size() > maxBytes)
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

inline bool onOff(std::string_view value, bool &out)
{
    if (value == "On")
        out = true;
    else if (value == "Off")
        out = false;
    else
        return false;
    return true;
}

inline bool slot(std::string_view value, uint32_t max, uint16_t &out)
{
    if (value.empty())
        return false;
    if (max > UINT16_MAX)
        max = UINT16_MAX;
    uint32_t parsed = 0;
    for (char c : value) {
        if (c < '0' || c > '9')
            return false;
        const uint32_t digit = unsigned(c - '0');
        if (digit > max || parsed > (max - digit) / 10)
            return false;
        parsed = parsed * 10 + digit;
    }
    out = uint16_t(parsed);
    return true;
}

inline int hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

struct Key {
    std::array<uint8_t, 32> bytes{};
    uint8_t size = 0;
    ~Key()
    {
        volatile uint8_t *p = bytes.data();
        for (size_t i = 0; i < bytes.size(); ++i)
            p[i] = 0;
        size = 0;
    }
};

inline bool channelKey(std::string_view value, bool primary, Key &out)
{
    Key candidate;
    if (value == "Default") {
        candidate.bytes[0] = 1;
        candidate.size = 1;
    } else if ((primary && value == "Open") || (!primary && value == "Inherit")) {
        candidate.size = 0;
    } else {
        if (value.size() != 32 && value.size() != 64)
            return false;
        candidate.size = value.size() / 2;
        for (unsigned i = 0; i < candidate.size; ++i) {
            const int hi = hexDigit(value[i * 2]), lo = hexDigit(value[i * 2 + 1]);
            if (hi < 0 || lo < 0)
                return false;
            candidate.bytes[i] = uint8_t((hi << 4) | lo);
        }
    }
    out = candidate;
    return true;
}

inline bool wifiPassword(std::string_view value)
{
    if (value == "Open")
        return true;
    if (value.size() < 8 || value.size() > 64)
        return false;
    for (char c : value)
        if (uint8_t(c) < 0x20 || uint8_t(c) > 0x7e || (value.size() == 64 && hexDigit(c) < 0))
            return false;
    return true;
}
} // namespace radio_settings
} // namespace flipctl
