#pragma once

#include <algorithm>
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
        Ink, Paper, Land, Grid, Street, Highway, Major, Water, Lake, Park, Forest, Rock, Sand, Pointer, Pin, Route
    };
    static constexpr uint16_t palette[] = {
        0x0000, 0xffff, rgb565(255, 247, 169), rgb565(222, 203, 121),
        rgb565(156, 131, 98), rgb565(231, 66, 49), rgb565(255, 157, 41), rgb565(115, 195, 247),
        rgb565(33, 134, 222), rgb565(181, 222, 132), rgb565(82, 158, 82), rgb565(148, 150, 148),
        rgb565(239, 211, 165), rgb565(33, 48, 165), rgb565(0, 101, 231), rgb565(206, 32, 173)};
    uint8_t packed[181][160];

    void put(int x, int y, uint8_t index)
    {
        if (unsigned(x) >= 320 || unsigned(y) >= 181)
            return;
        auto &b = packed[y][x / 2];
        b = x & 1 ? (b & 0x0f) | (index << 4) : (b & 0xf0) | index;
    }

    uint16_t pixel(int x, int y) const
    {
        return palette[(packed[y][x / 2] >> ((x & 1) * 4)) & 15];
    }

    // Raster tiles have no feature tags. Preserve hue for roads, water and
    // vegetation, and give near-white land the Quest-style yellow background.
    static uint8_t tileColor(int r, int g, int b)
    {
        if (std::max({r, g, b}) < 75)
            return Ink;
        if (b > r + 18 && b >= g)
            return b - r > 115 ? Lake : Water;
        if (g > r + 6 && g > b + 8)
            return g < 166 ? Forest : Park;
        if (r > g + 40 && b > g + 35)
            return Route;
        if (r > g + 27)
            return g < 129 ? Highway : Major;
        if (b + 28 < g)
            return Sand;
        if (r > 241 && g > 241 && b > 241)
            return Paper;
        if (r > 205)
            return Land;
        return r > 156 ? Rock : Street;
    }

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
    // Dirty byte ranges, exclusive right edge. No second framebuffer or hash collisions.
    struct Range { uint8_t first, end; };
    Range changed[240]{};
    void begin(bool full = false)
    {
        for (auto &row : changed)
            row = full ? Range{0, 40} : Range{40, 0};
    }
    void mapChanged()
    {
        std::fill(changed + 36, changed + 217, Range{0, 40});
    }
    template <class Send> void strips(Send send) const
    {
        for (unsigned y = 0; y < 240;) {
            if (!changed[y].end) {
                ++y;
                continue;
            }
            const unsigned start = y;
            unsigned left = 40, right = 0;
            while (y < 240 && y < start + 12 && changed[y].end) {
                left = std::min<unsigned>(left, changed[y].first);
                right = std::max<unsigned>(right, changed[y++].end);
            }
            send(left * 8, start, (right - left) * 8, y - start);
        }
    }
    void damage(int x0, int y0, int x1, int y1)
    {
        const int first = std::max(0, x0) / 8;
        const int end = (std::min(320, x1) + 7) / 8;
        if (first >= end)
            return;
        for (int y = std::max(0, y0); y < std::min(181, y1); ++y) {
            auto &r = changed[36 + y];
            r.first = std::min<int>(r.first, first);
            r.end = std::max<int>(r.end, end);
        }
    }
    void store(unsigned column, unsigned y, uint8_t value)
    {
        if (bits[y][column] == value)
            return;
        bits[y][column] = value;
        auto &row = changed[y];
        row.first = std::min<unsigned>(row.first, column);
        row.end = std::max<unsigned>(row.end, column + 1);
    }
    void put(unsigned x, unsigned y, bool amber)
    {
        const uint8_t mask = 1u << (x & 7);
        const auto b = bits[y][x >> 3];
        store(x >> 3, y, amber ? b | mask : b & ~mask);
    }
    void expand(unsigned y, uint16_t *row, unsigned start = 0, unsigned length = 320) const
    {
        if (map && y >= 36 && y < 217) {
            for (unsigned x = start; x < start + length; ++x)
                row[x - start] = map->pixel(x, y - 36);
            if (overlay)
                overlay->paint(y - 36, start, start + length, row);
        } else {
            for (unsigned x = start; x < start + length; ++x)
                row[x - start] = bits[y][x >> 3] & (1u << (x & 7)) ? 0xfc00 : 0x0000;
        }
    }
};
static_assert(sizeof(Raster::bits) == 9600);
} // namespace flipctl
