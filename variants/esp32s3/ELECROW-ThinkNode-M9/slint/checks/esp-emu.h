#pragma once
#include "../MapSet.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <SD.h>
#include <esp_rom_sys.h>
#include <esp_rom_uart.h>
#include <esp_timer.h>

// Only the simulator build mounts a read-only test card. Bytes come from the emulated SPI controller.
struct FileSource final : flipctl::carto::Source {
    fs::File input;
    unsigned reads = 0, bytes = 0;
    FileSource() = default;
    explicit FileSource(const char *path)
        : input(std::strcmp(path, "world") == 0 ? LittleFS.open("/Garmin/gmapbmap.img", FILE_READ) : SD.open(path, FILE_READ))
    {
        assert(input);
    }
    uint32_t size() const override { return input ? input.size() : 0; }
    bool read(uint32_t pos, uint8_t *dst, size_t count) override
    {
        ++reads;
        bytes += count;
        return input && input.seek(pos) && input.read(dst, count) == count;
    }
};

inline void captureLcd(const char *name, const uint16_t *pixels)
{
    static constexpr char hex[] = "0123456789abcdef";
    esp_rom_printf("\n@LCD %s\n", name);
    // Lossless RGB565 runs include terrain, fleet overlays and all partial LCD transfers.
    for (unsigned y = 0; y < 240; ++y) {
        char row[320 * 6 + 1];
        unsigned n = 0;
        for (unsigned x = 0; x < 320;) {
            const auto ink = pixels[320 * y + x];
            unsigned count = 1;
            while (count < 255 && x + count < 320 && pixels[320 * y + x + count] == ink)
                ++count;
            row[n++] = hex[count >> 4];
            row[n++] = hex[count & 15];
            for (int bit = 12; bit >= 0; bit -= 4)
                row[n++] = hex[(ink >> bit) & 15];
            x += count;
        }
        row[n] = 0;
        for (unsigned i = 0; i < n; i += 96) {
            char chunk[97];
            unsigned len = std::min(n - i, 96u);
            memcpy(chunk, row + i, len);
            chunk[len] = 0;
            esp_rom_printf("%s", chunk);
        }
        esp_rom_printf("\n");
    }
    esp_rom_printf("@END %s\n", name);
}

inline bool captureSelected(const char *name)
{
    if (!std::strncmp(name, "list-", 5) || !std::strncmp(name, "full-", 5))
        return true;
    if (!std::strncmp(name, "virpazar-", 9) && std::atoi(name + 9) % 12 == 0)
        return true;
    if (!std::strncmp(name, "follow-", 7) && std::atoi(name + 7) % 12 == 0)
        return true;
    for (const char *key :
         {"home",        "nodes",        "chats",         "wifi-ttls-ru", "wifi-ttls",      "invite-08",
          "invite-19",   "wifi-private", "wifi-peap",     "wifi-scan",    "world-adriatic", "follow-000",
          "follow-075",  "follow-149",   "follow-299",    "wp-guide",     "wp-pan",         "navigation-received",
          "broker-main", "scanner-live", "detector-live", "work",         "chat",           "radio-off",
          "home-ru",     "wp-card",      "connection",    "power-profile"})
        if (!strcmp(name, key))
            return true;
    return false;
}

// Each replay gets a fresh Slint platform. UART injection selects extra test cases before startup.
static void emuCase()
{
    uint8_t mode = 0;
    esp_rom_printf("QA SELECT\n");
    for (int i = 0; i < 20; ++i) {
        delay(5);
        if (esp_rom_output_rx_one_char(&mode) == 0)
            break;
    }
    esp_rom_printf("QA mode=%u\n", unsigned(mode));
    if (mode == 'B')
        setenv("M9_BENCH_ONLY", "1", 1);
    if (mode == 'F')
        setenv("M9_FULL_STEPS", "768", 1);
    if (mode == 'L')
        setenv("M9_LIST_STEPS", "512", 1);
    if (mode == 'C')
        setenv("M9_CHAT_TEST", "1", 1);
    if (mode == 'S' || mode == 'R')
        setenv("M9_INVITE_DEMO", mode == 'S' ? "send" : "receive", 1);
    if (mode == 'W')
        setenv("M9_WAYPOINT_DEMO", "1", 1);
}
