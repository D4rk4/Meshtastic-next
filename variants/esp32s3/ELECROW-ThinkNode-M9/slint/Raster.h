#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

namespace flipctl
{
constexpr uint16_t rgb565(unsigned r, unsigned g, unsigned b)
{
    return ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3);
}

// A 16-entry daylight palette for the map area only. UI rows are 1 bpp.
struct MapPixels {
    enum Color : uint8_t {
        Ink,
        Paper,
        Land,
        Grid,
        Street,
        Highway,
        Major,
        Water,
        Lake,
        Park,
        Forest,
        Rock,
        Sand,
        Pointer,
        Pin,
        Route
    };
    static constexpr uint16_t palette[] = {0x0000,
                                           0xffff,
                                           rgb565(255, 247, 169),
                                           rgb565(222, 203, 121),
                                           rgb565(156, 131, 98),
                                           rgb565(231, 66, 49),
                                           rgb565(255, 157, 41),
                                           rgb565(115, 195, 247),
                                           rgb565(33, 134, 222),
                                           rgb565(181, 222, 132),
                                           rgb565(82, 158, 82),
                                           rgb565(148, 150, 148),
                                           rgb565(239, 211, 165),
                                           rgb565(33, 48, 165),
                                           rgb565(0, 101, 231),
                                           rgb565(206, 32, 173)};
    alignas(4) uint8_t packed[181][160];

    void put(int x, int y, uint8_t index)
    {
        if (unsigned(x) >= 320 || unsigned(y) >= 181)
            return;
        auto &b = packed[y][x / 2];
        b = x & 1 ? (b & 0x0f) | (index << 4) : (b & 0xf0) | index;
    }

    void fill(int start, int end, int y, uint8_t index)
    {
        if (start >= end)
            return;
        if (start & 1)
            put(start++, y, index);
        if (start < end)
            std::memset(packed[y] + start / 2, index * 0x11, (end - start) / 2);
        if (end & 1)
            put(end - 1, y, index);
    }

    uint16_t pixel(int x, int y) const { return palette[(packed[y][x / 2] >> ((x & 1) * 4)) & 15]; }
};
static_assert(sizeof(MapPixels) == 28960);

// Compose dynamic markers while expanding a scanline. The underlying map
// stays intact, so moving a marker needs neither an IMG read nor a second map.
struct MapOverlay {
    virtual void paint(int y, int left, int right, uint16_t *row) const = 0;
};

struct Raster {
    const MapOverlay *overlay = nullptr;
    uint8_t bits[240][40];
    MapPixels *map = nullptr;
    static constexpr unsigned stripRows = 8;
    static constexpr uint64_t fullRow = (uint64_t{1} << 40) - 1;
    uint64_t changed[240]{};
    bool inverted = false;

    void begin(bool full = false) { std::fill_n(changed, 240, full ? fullRow : 0); }
    void setInverted(bool value)
    {
        if (inverted == value)
            return;
        inverted = value;
        for (unsigned y = 0; y < 240; ++y)
            if (!map || y < 36 || y >= 217)
                changed[y] = fullRow;
    }
    void mapChanged() { std::fill(changed + 36, changed + 217, fullRow); }
    void compareMap(MapPixels &previous)
    {
        // Eight pixels share one packed word. Compare exactly and update
        // the PSRAM shadow only where that word changed.
        for (unsigned y = 0; y < 181; ++y) {
            uint64_t mask = 0;
            for (unsigned i = 0; i < 40; ++i) {
                auto *old = previous.packed[y] + 4 * i;
                const auto *next = map->packed[y] + 4 * i;
                if (std::memcmp(old, next, 4)) {
                    std::memcpy(old, next, 4);
                    mask |= uint64_t{1} << i;
                }
            }
            changed[y + 36] |= mask;
        }
    }

    template <class Send> void strips(Send send) const
    {
        for (unsigned y = 0; y < 240;) {
            if (!changed[y]) {
                ++y;
                continue;
            }
            const unsigned start = y;
            uint64_t mask = 0;
            while (y < 240 && y < start + stripRows && changed[y])
                mask |= changed[y++];
            // Bridge short gaps instead of reopening the SPI window.
            mask |= (mask << 1) & (mask >> 1);
            const auto gaps = (mask << 1) & (mask >> 2);
            mask |= gaps | (gaps << 1);
            while (mask) {
                const unsigned left = std::countr_zero(mask);
                const unsigned width = std::countr_one(mask >> left);
                send(left * 8, start, width * 8, y - start);
                mask &= ~((uint64_t{1} << (left + width)) - 1);
            }
        }
    }
    void damage(int x0, int y0, int x1, int y1)
    {
        const int first = std::max(0, x0) / 8;
        const int end = (std::min(320, x1) + 7) / 8;
        if (first >= end)
            return;
        const auto mask = (uint64_t{1} << end) - (uint64_t{1} << first);
        for (int y = std::max(0, y0); y < std::min(181, y1); ++y)
            changed[36 + y] |= mask;
    }
    static uint8_t packAligned8(const uint16_t *src)
    {
        // Threshold two RGB565 red fields at once. Mask the high bit before adding to avoid inter-lane carry.
        const auto pair = [](const uint16_t *p) {
            uint32_t v;
            __builtin_memcpy(&v, __builtin_assume_aligned(p, 4), 4);
            return (v & ((v & 0x7fff7fffU) + 0x30003000U) & 0x80008000U) >> 15;
        };
        auto bits = pair(src) | (pair(src + 2) << 2) | (pair(src + 4) << 4) | (pair(src + 6) << 6);
        if constexpr (std::endian::native == std::endian::little)
            return bits | (bits >> 15);
        else
            return (bits << 1) | (bits >> 16);
    }

    void pack(unsigned y, unsigned start, const uint16_t *src, unsigned len)
    {
        unsigned i = 0;
        for (; i < len && (start + i) % 8; ++i)
            put(start + i, y, (src[i] >> 11) >= 26);
        if (i < len && (reinterpret_cast<uintptr_t>(src + i) & 3) == 0) {
            for (; i + 8 <= len; i += 8)
                store((start + i) / 8, y, packAligned8(src + i));
        } else {
            for (; i + 8 <= len; i += 8) {
                uint8_t packed = 0;
                for (int bit = 0; bit < 8; ++bit)
                    packed |= ((src[i + bit] >> 11) >= 26) << bit;
                store((start + i) / 8, y, packed);
            }
        }
        for (; i < len; ++i)
            put(start + i, y, (src[i] >> 11) >= 26);
    }

    void redLine(unsigned y, const uint8_t *line)
    {
        // Adding six sets bit 5 at red >= 26. Gather the eight threshold bits into one byte.
        for (unsigned x = 0; x < 40; ++x) {
            uint32_t lo, hi;
            __builtin_memcpy(&lo, __builtin_assume_aligned(line + x * 8, 4), 4);
            __builtin_memcpy(&hi, __builtin_assume_aligned(line + x * 8 + 4, 4), 4);
            if constexpr (std::endian::native == std::endian::big) {
                lo = __builtin_bswap32(lo);
                hi = __builtin_bswap32(hi);
            }
            const uint32_t flags = (((lo + 0x06060606U) >> 5) & 0x01010101U) | (((hi + 0x06060606U) >> 1) & 0x10101010U);
            store(x, y, (flags * 0x01020408U) >> 24);
        }
    }

    void store(unsigned column, unsigned y, uint8_t value)
    {
        if (bits[y][column] == value)
            return;
        bits[y][column] = value;
        changed[y] |= uint64_t{1} << column;
    }
    void put(unsigned x, unsigned y, bool amber)
    {
        const uint8_t mask = 1u << (x & 7);
        const auto b = bits[y][x >> 3];
        store(x >> 3, y, amber ? b | mask : b & ~mask);
    }
    void expand(unsigned y, uint16_t *row, unsigned start = 0, unsigned length = 320) const
    {
        const auto pair = [](uint16_t *out, const uint16_t *in) {
            __builtin_memcpy(__builtin_assume_aligned(out, 4), __builtin_assume_aligned(in, 4), 4);
        };
        if (map && y >= 36 && y < 217) {
            alignas(4) static constexpr auto pairs = [] {
                std::array<std::array<uint16_t, 2>, 256> table{};
                for (unsigned i = 0; i < table.size(); ++i)
                    table[i] = {MapPixels::palette[i & 15], MapPixels::palette[i >> 4]};
                return table;
            }();
            const auto *src = map->packed[y - 36];
            unsigned i = 0;
            if ((start & 1) && length)
                row[i++] = map->pixel(start, y - 36);
            if (i + 1 < length && (reinterpret_cast<uintptr_t>(row + i) & 3) == 0) {
                for (; i + 1 < length; i += 2)
                    pair(row + i, pairs[src[(start + i) / 2]].data());
            } else {
                for (; i + 1 < length; i += 2)
                    std::memcpy(row + i, pairs[src[(start + i) / 2]].data(), sizeof(uint16_t) * 2);
            }
            if (i < length)
                row[i] = map->pixel(start + i, y - 36);
            if (overlay)
                overlay->paint(y - 36, start, start + length, row);
        } else {
            alignas(4) static constexpr auto quads = [] {
                std::array<std::array<uint16_t, 4>, 16> table{};
                for (unsigned i = 0; i < table.size(); ++i)
                    for (unsigned bit = 0; bit < 4; ++bit)
                        table[i][bit] = i & (1u << bit) ? 0xfc00 : 0;
                return table;
            }();
            const auto *src = bits[y];
            unsigned x = start;
            const auto end = start + length;
            const uint8_t flip = inverted ? 0xff : 0;
            auto emit = [&](unsigned column) {
                row[column - start] = (src[column >> 3] ^ flip) & (1u << (column & 7)) ? 0xfc00 : 0;
            };
            while (x < end && (x & 7))
                emit(x++);
            if (x + 8 <= end && (reinterpret_cast<uintptr_t>(row + (x - start)) & 3) == 0) {
                auto *dst = row + (x - start);
                for (; x + 8 <= end; x += 8, dst += 8) {
                    const uint8_t v = src[x >> 3] ^ flip;
                    const auto *lo = quads[v & 15].data();
                    const auto *hi = quads[v >> 4].data();
                    pair(dst, lo);
                    pair(dst + 2, lo + 2);
                    pair(dst + 4, hi);
                    pair(dst + 6, hi + 2);
                }
            } else {
                for (; x + 8 <= end; x += 8) {
                    const uint8_t v = src[x >> 3] ^ flip;
                    std::memcpy(row + (x - start), quads[v & 15].data(), 8);
                    std::memcpy(row + (x - start) + 4, quads[v >> 4].data(), 8);
                }
            }
            while (x < end)
                emit(x++);
        }
    }
};
static_assert(sizeof(Raster::bits) == 9600);
} // namespace flipctl
