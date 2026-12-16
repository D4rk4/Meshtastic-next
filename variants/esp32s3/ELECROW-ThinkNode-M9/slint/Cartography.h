#pragma once
#include "GeoView.h"
#include "Raster.h"
#include <cstdio>
#include <cstdlib>

namespace flipctl::carto
{
using P = geo::Pixel;
using C = MapPixels;
#include "../fonts/mapfont.inc"

inline int width(const char *text)
{
    int w = 0;
    for (; *text; ++text)
        if (*text >= 32 && *text <= 126)
            w += glyphs[*text - 32][0];
    return w;
}

inline void label(C &out, int x, int y, const char *text, uint8_t ink, uint8_t halo)
{
    const int left = x;
    for (int pass = 0; pass < 2; ++pass) {
        x = left;
        for (auto *s = text; *s; ++s) {
            if (*s < 32 || *s > 126)
                continue;
            const auto &glyph = glyphs[*s - 32];
            for (int j = 0; j < 12; ++j)
                for (int i = 0; i < glyph[0]; ++i)
                    if (glyph[j + 1] & (1u << i)) {
                        if (pass)
                            out.put(x + i, y + j, ink);
                        else
                            for (int dy = -1; dy <= 1; ++dy)
                                for (int dx = -1; dx <= 1; ++dx)
                                    out.put(x + i + dx, y + j + dy, halo);
                    }
            x += glyph[0];
        }
    }
}

inline void line(C &out, P a, P b, uint8_t color, int radius = 0)
{
    if (std::max(a.x, b.x) < -radius || std::min(a.x, b.x) >= 320 + radius ||
        std::max(a.y, b.y) < -radius || std::min(a.y, b.y) >= 181 + radius)
        return;
    const int dx = std::abs(b.x - a.x), dy = -std::abs(b.y - a.y);
    int err = dx + dy;
    for (;;) {
        for (int j = -radius; j <= radius; ++j)
            for (int i = -radius; i <= radius; ++i)
                if (i * i + j * j <= radius * radius + radius / 2)
                    out.put(a.x + i, a.y + j, color);
        if (a.x == b.x && a.y == b.y)
            break;
        const int e = 2 * err;
        if (e >= dy) {
            err += dy;
            a.x += a.x < b.x ? 1 : -1;
        }
        if (e <= dx) {
            err += dx;
            a.y += a.y < b.y ? 1 : -1;
        }
    }
}

// White, notched north pointer with an inset N. The chart stays north-up.
inline void north(C &out)
{
    constexpr int x = 16, y = 4;
    for (int j = 0; j <= 25; ++j) {
        const int half = (j * 9 + 12) / 25;
        for (int i = -half; i <= half; ++i) {
            const int base = 20 + (std::abs(i) * 5 + 4) / 9;
            if (j <= base)
                out.put(x + i, y + j, std::abs(i) == half || j == base ? C::Ink : C::Paper);
        }
    }
    line(out, {x-3, y+11}, {x-3, y+18}, C::Ink);
    line(out, {x-3, y+11}, {x+3, y+18}, C::Ink);
    line(out, {x+3, y+11}, {x+3, y+18}, C::Ink);
}

inline int scaleMeters(const geo::View &view)
{
    const double mpp = view.metersPerPixel();
    int meters = 1;
    while (meters * 10 < mpp * 64)
        meters *= 10;
    if (meters * 5 < mpp * 64)
        meters *= 5;
    else if (meters * 2 < mpp * 64)
        meters *= 2;
    return meters;
}

inline void legend(C &out, const geo::View &view)
{
    const int meters = scaleMeters(view);
    const int end = 7 + int(std::round(meters / view.metersPerPixel()));
    char text[24];
    if (meters >= 1000)
        snprintf(text, sizeof(text), "%d km", meters / 1000);
    else
        snprintf(text, sizeof(text), "%d m", meters);
    for (int y = 159; y <= 178; ++y)
        line(out, {3, y}, {std::max(49, end + 4), y}, C::Paper);
    label(out, 7, 160, text, C::Ink, C::Paper);
    line(out, {7, 175}, {end, 175}, C::Ink);
    line(out, {7, 172}, {7, 175}, C::Ink);
    line(out, {end, 172}, {end, 175}, C::Ink);
    north(out);
}
} // namespace flipctl::carto
