#pragma once
#include "Language.h"
#include <cstdint>
#include <cstring>

namespace flipctl
{
struct UiProfile {
    static constexpr size_t length = 12;
    uint8_t bytes[length]{};
    uint16_t checksum() const
    {
        uint16_t crc = 0xffff;
        for (size_t i = 0; i < length - 2; ++i) {
            crc ^= uint16_t(bytes[i]) << 8;
            for (unsigned bit = 0; bit < 8; bit++)
                crc = uint16_t(crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0);
        }
        return crc;
    }
    unsigned timeout() const { return bytes[6] | unsigned(bytes[7]) << 8; }
    bool valid() const
    {
        return !std::memcmp(bytes, "M9U1", 4) && localeInfo(languageFromWire(bytes[4])).wire == bytes[4] &&
               (bytes[5] == 0 || bytes[5] >= 10) && timeout() <= 900 && bytes[8] <= 2 && bytes[9] <= 3 &&
               checksum() == (bytes[10] | uint16_t(bytes[11]) << 8);
    }
    template <class Settings> bool encode(const Settings &source, bool lightTheme)
    {
        if (source.screen_timeout > 900 || unsigned(source.language) > 255 || source.keyboard_backlight > 2)
            return false;
        std::memcpy(bytes, "M9U1", 4);
        bytes[4] = uint8_t(source.language);
        bytes[5] = uint8_t(source.screen_brightness);
        bytes[6] = uint8_t(source.screen_timeout);
        bytes[7] = uint8_t(source.screen_timeout >> 8);
        bytes[8] = uint8_t(source.keyboard_backlight);
        bytes[9] = (lightTheme ? 1 : 0) | (source.banner_enabled ? 2 : 0);
        const auto crc = checksum();
        bytes[10] = uint8_t(crc);
        bytes[11] = uint8_t(crc >> 8);
        return valid();
    }
    bool light() const { return bytes[9] & 1; }
    template <class Settings> void apply(Settings &dest) const
    {
        dest.language = static_cast<decltype(dest.language)>(bytes[4]);
        dest.screen_brightness = bytes[5];
        dest.screen_timeout = timeout();
        dest.keyboard_backlight = static_cast<decltype(dest.keyboard_backlight)>(bytes[8]);
        dest.banner_enabled = bytes[9] & 2;
    }
};
} // namespace flipctl
