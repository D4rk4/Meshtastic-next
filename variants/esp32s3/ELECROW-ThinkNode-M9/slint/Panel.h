#pragma once
#include "FSCommon.h"
#include "Raster.h"
#include "SPILock.h"
#include <Arduino.h>

namespace flipctl
{
// The radio and card already own an initialized SPI_HSPI. Do not initialize a
// second host on the same pins. Each strip is its own complete SPI transaction.
class LCD
{
    bool pwm = false;
    int lastBrightness = -1;
    alignas(4) uint16_t staging[320 * Raster::stripRows];

    static void command(uint8_t cmd, std::initializer_list<uint8_t> args = {})
    {
        digitalWrite(ST7789_RS, LOW);
        SPI_HSPI.transfer(cmd);
        digitalWrite(ST7789_RS, HIGH);
        for (auto v : args)
            SPI_HSPI.transfer(v);
    }

    struct Transaction {
        concurrency::LockGuard guard{spiLock};
        uint32_t *peak;
        uint32_t started;
        explicit Transaction(uint32_t *hold = nullptr) : peak(hold), started(micros())
        {
            SPI_HSPI.beginTransaction(SPISettings(SPI_FREQUENCY, MSBFIRST, SPI_MODE0));
            digitalWrite(ST7789_CS, LOW);
        }
        ~Transaction()
        {
            digitalWrite(ST7789_CS, HIGH);
            SPI_HSPI.endTransaction();
            if (peak)
                *peak = std::max(*peak, uint32_t(micros() - started));
        }
    };

  public:
    uint32_t peakHoldUs = 0;
    uint64_t pixelBytes = 0;

    void brightness(uint8_t level)
    {
        if (level == lastBrightness)
            return;
        lastBrightness = level;
        if (pwm)
            ledcWrite(ST7789_BL, 255 - level);
        else
            digitalWrite(ST7789_BL, level ? LOW : HIGH);
    }

    void begin()
    {
        pinMode(ST7789_BL, OUTPUT);
        digitalWrite(ST7789_BL, HIGH);
        pwm = ledcAttach(ST7789_BL, TFT_PWM_FREQ, 8);
        brightness(0);
        pinMode(ST7789_RS, OUTPUT);
        pinMode(ST7789_RESET, OUTPUT);
        digitalWrite(ST7789_RESET, LOW);
        delay(20);
        digitalWrite(ST7789_RESET, HIGH);
        delay(120);
        {
            Transaction t;
            command(0x11); // Sleep out
        }
        delay(120);
        Transaction t;
        command(0x3a, {0x55}); // 16-bit pixel format
        command(0x36, {0xb8}); // MY | MV | ML | BGR, M9 landscape rotation 3
        command(0x21);
        command(0x13);
        command(0x29);
    }

    void flush(const Raster &pixels)
    {
        pixels.strips([&](unsigned x, unsigned y, unsigned width, unsigned height) {
            for (unsigned j = 0; j < height; ++j)
                pixels.expand(y + j, staging + j * width, x, width);
            const uint32_t size = width * height * sizeof(uint16_t);
            pixelBytes += size;
            Transaction t(&peakHoldUs);
            const unsigned end = x + width - 1;
            command(0x2a, {uint8_t(x >> 8), uint8_t(x), uint8_t(end >> 8), uint8_t(end)});
            command(0x2b, {0, uint8_t(y), 0, uint8_t(y + height - 1)});
            command(0x2c);
            SPI_HSPI.writePixels(staging, size);
        });
    }
};
} // namespace flipctl
