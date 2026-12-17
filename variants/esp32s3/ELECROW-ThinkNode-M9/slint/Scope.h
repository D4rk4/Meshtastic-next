#pragma once
#include "Raster.h"
#include "ToolSignal.h"
#include <array>
#include <cstdint>
#include <cstdlib>

namespace flipctl::tools
{
// The instrument artwork shares the monochrome LCD buffer. Compose a small
// patch first so erasing the old sweep never dirties the entire instrument.
template <int Width, int Height> struct Scope {
    static_assert(Width % 8 == 0);
    uint8_t bits[Height][Width / 8]{};

    void dot(int x, int y, bool ink = true)
    {
        if (unsigned(x) >= Width || unsigned(y) >= Height)
            return;
        const auto mask = 1u << (x & 7);
        auto &v = bits[y][x / 8];
        v = ink ? v | mask : v & ~mask;
    }

    void rect(int x, int y, int w, int h, bool ink = true)
    {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i)
                dot(x + i, y + j, ink);
    }

    void line(int x, int y, int u, int v)
    {
        const int dx = std::abs(u - x), dy = -std::abs(v - y);
        int e = dx + dy;
        while (true) {
            dot(x, y);
            if (x == u && y == v)
                break;
            const int d = 2 * e;
            if (d >= dy) {
                e += dy;
                x += x < u ? 1 : -1;
            }
            if (d <= dx) {
                e += dx;
                y += y < v ? 1 : -1;
            }
        }
    }

    void ring(int x, int y, int radius, bool dashed = false)
    {
        int u = radius, v = 0, e = 1 - radius;
        while (u >= v) {
            if (!dashed || !(v % 3))
                for (int a : {-1, 1})
                    for (int b : {-1, 1}) {
                        dot(x + a * u, y + b * v);
                        dot(x + a * v, y + b * u);
                    }
            ++v;
            if (e < 0)
                e += 2 * v + 1;
            else
                e += 2 * (v - --u) + 1;
        }
    }

    void commit(Raster &out, unsigned left, unsigned top, bool inverted = false) const
    {
        for (unsigned y = 0; y < Height; ++y)
            for (unsigned x = 0; x < Width / 8; ++x)
                out.store(left / 8 + x, y + top, bits[y][x] ^ (inverted ? 255 : 0));
    }
};

inline int level(int rssi, int height)
{
    if (!rssi || height <= 0)
        return 0;
    const int value = int(int64_t(std::clamp(rssi, -130, -60) + 130) * height / 70);
    return std::clamp(value, 1, height);
}

struct SignalTrace {
    uint32_t peer = 0, last = 0;
    int samples[36]{};
    uint32_t sampleAt[36]{};
    unsigned size = 0;
    void sample(uint32_t id, uint32_t sequence, int value) { sample(id, sequence, value, value != 0); }
    void sample(uint32_t id, uint32_t sequence, int value, bool valid, uint32_t at = 0)
    {
        if (id != peer) {
            size = 0;
            peer = id;
        }
        if (!valid || (size && last == sequence))
            return;
        last = sequence;
        if (size == std::size(samples)) {
            std::move(samples + 1, samples + size, samples);
            std::move(sampleAt + 1, sampleAt + size, sampleAt);
            --size;
        }
        samples[size] = value;
        sampleAt[size++] = at;
    }
    void discardExpired(uint32_t now)
    {
        unsigned kept = 0;
        for (unsigned i = 0; i < size; ++i) {
            if (!freshSignal(true, sampleAt[i], now))
                continue;
            samples[kept] = samples[i];
            sampleAt[kept++] = sampleAt[i];
        }
        size = kept;
    }
    void paint(Raster &out) const
    {
        Scope<288, 48> graph;
        for (int x = 0; x < 288; x += 6)
            for (int y : {5, 24, 43})
                graph.dot(x, y);
        for (unsigned i = 0; i < size; ++i) {
            const int x = 287 - 8 * (size - i) + 1;
            const int h = level(samples[i] ? samples[i] : 1, 44);
            graph.rect(x, 47 - h, 5, h);
            graph.rect(x, 44 - h, 5, 1);
        }
        graph.commit(out, 16, 95);
    }
};

inline void beacon(Raster &out, unsigned phase)
{
    Scope<128, 112> p;
    constexpr int x = 64, y = 51;
    for (int r : {28, 41, 50})
        p.ring(x, y, r, true);
    for (int k = 0; k < 2; ++k) {
        const int r = 11 + 2 * ((phase + k * 11) % 22);
        p.ring(x, y, r);
        p.ring(x, y, r + 1);
    }
    p.rect(x - 15, y + 4, 31, 44, false);
    for (int i : {-1, 1}) {
        p.line(x, y, x + 12 * i, y + 43);
        p.line(x + i, y, x + 13 * i, y + 43);
        p.line(x - 5 * i, y + 18, x + 9 * i, y + 31);
        p.line(x - 9 * i, y + 31, x + 12 * i, y + 42);
    }
    p.rect(x - 15, y + 43, 31, 3);
    p.ring(x, y, 7);
    p.ring(x, y, 6);
    p.rect(x - 3, y - 3, 7, 7);
    p.commit(out, 8, 49);
}

inline void routeLink(Raster &out, unsigned phase, bool tracing)
{
    Scope<288, 40> path;
    for (int x : {26, 261}) {
        path.ring(x, 20, 15);
        path.ring(x, 20, 14);
        path.rect(x - 5, 15, 11, 11);
        path.rect(x - 3, 17, 7, 7, false);
        path.rect(x - 1, 19, 3, 3);
    }
    for (int x = 48; x < 240; x += 8)
        path.rect(x, 20, 4, 1);
    for (int i = 0; i < 3; ++i) {
        const int x = tracing ? 50 + ((int(phase) * 8 + i * 64) % 192) : 128 + i * 12;
        path.line(x, 15, x + 5, 20);
        path.line(x, 25, x + 5, 20);
    }
    path.commit(out, 16, 49);
}
} // namespace flipctl::tools
