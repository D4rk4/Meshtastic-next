#pragma once

#include "../FlipCtlModel.h"
#include "Atlas.h"
#include "Cartography.h"
#include <array>

namespace flipctl
{
class Fleet final : public MapOverlay
{
    static constexpr int limit = 32;
    static constexpr auto white = uint16_t(0xffff), black = uint16_t(0);
    static constexpr auto green = rgb565(0, 144, 92), pink = rgb565(200, 8, 118);

    struct Target {
        uint32_t id;
        int16_t x, y, dx, dy; // unit course vector in Q8, LCD y increases south
        int16_t tagX, tagY;
        uint8_t tagWidth;
        bool own, selected, moving;
        char name[5];

        bool operator==(const Target &) const = default;
        uint16_t color() const { return own ? black : selected ? pink : green; }
        void invalidate(Raster &r) const
        {
            r.damage(x - 13, y - 13, x + 14, y + 14);
            if (tagWidth)
                r.damage(tagX, tagY, tagX + tagWidth, tagY + 14);
        }
    };
    std::array<Target, limit> targets{};
    int count = 0, bottom = 181;

    static bool overlaps(int x, int y, int w, int h, int a, int b, int c, int d)
    {
        return x < a + c && a < x + w && y < b + d && b < y + h;
    }

    // Try the same corner first even when course changes. Avoid obscuring
    // other targets, already placed labels, the scale and the north arrow.
    void place(Target &t, const Target *items, int size) const
    {
        if (!*t.name)
            return;
        const int w = carto::width(t.name) + 8;
        for (const int v : {-1, 1})
            for (const int h : {1, -1}) {
                const int x = t.x + (h > 0 ? 10 : -w - 10), y = t.y + (v > 0 ? 5 : -19);
                if (x < 1 || x + w >= 320 || y < 1 || y + 14 >= bottom || (x < 30 && y < 33) || (x < 74 && y > 141))
                    continue;
                bool clear = true;
                for (int i = 0; i < size; ++i) {
                    const auto &p = items[i];
                    if ((t.id != p.id && overlaps(x, y, w, 14, p.x - 11, p.y - 11, 23, 23)) ||
                        (p.tagWidth && overlaps(x, y, w, 14, p.tagX - 1, p.tagY - 1, p.tagWidth + 2, 16))) {
                        clear = false;
                        break;
                    }
                }
                if (clear) {
                    t.tagX = x;
                    t.tagY = y;
                    t.tagWidth = w;
                    return;
                }
            }
    }

  public:
    template <class Include = geo::AllNodes>
    void update(Raster &r, const geo::View &camera, const NodeStore::Records &nodes, uint32_t own, uint32_t focus, uint32_t now,
                bool atlas, Include allowed = {})
    {
        bottom = atlas ? 160 : 181;
        std::array<Target, limit> next{};
        int n = 0;
        geo::Atlas view{camera, focus};
        view.visit(
            nodes, own, limit, bottom,
            [&](const NodeRecord &node, geo::Pixel pos) {
                auto &t = next[n++];
                t.id = node.id;
                t.x = pos.x;
                t.y = pos.y;
                t.own = node.id == own;
                t.selected = !t.own && node.id == focus;
                const auto &motion = node.motion;
                if (motion.moving(now, t.own)) {
                    const float a = motion.course * float(geo::pi / 180);
                    t.dx = std::lround(256 * std::sin(a));
                    t.dy = std::lround(-256 * std::cos(a));
                    t.moving = true;
                }
                if (!t.own && (t.moving || t.selected)) {
                    const char *name = node.user.short_name;
                    if (*name && std::all_of(name, name + strnlen(name, 4), [](char c) { return c >= 32 && c <= 126; }))
                        memcpy(t.name, name, 4);
                    else
                        snprintf(t.name, sizeof(t.name), "%04X", unsigned(node.id & 0xffff));
                }
            },
            allowed);
        int labels = 0;
        for (int i = n - 1; i >= 0 && labels < 8; --i) {
            place(next[i], next.data(), n);
            labels += next[i].tagWidth != 0;
        }
        for (int i = 0; i < std::max(n, count); ++i) {
            if (i < n && i < count && targets[i] == next[i])
                continue;
            if (i < count)
                targets[i].invalidate(r);
            if (i < n)
                next[i].invalidate(r);
        }
        count = n;
        std::copy_n(next.begin(), n, targets.begin());
        r.overlay = this;
    }

    uint32_t nextPeer(uint32_t current) const
    {
        uint32_t first = 0, after = 0;
        for (int i = 0; i < count; ++i) {
            const auto &t = targets[i];
            if (t.own)
                continue;
            if (!first || t.id < first)
                first = t.id;
            if (t.id > current && (!after || t.id < after))
                after = t.id;
        }
        return after ? after : first;
    }

    void paint(int y, int left, int right, uint16_t *row) const override
    {
        if (y >= bottom)
            return;
        auto put = [&](int x, uint16_t color) {
            if (x >= left && x < right)
                row[x - left] = color;
        };
        for (int i = 0; i < count; ++i) {
            const auto &t = targets[i];
            const int v = y - t.y;
            if (std::abs(v) > 13)
                continue;
            for (int u = -13; u <= 13; ++u) {
                if (!t.moving) {
                    // Unknown motion is a dot, never an implied northbound course.
                    const int d = u * u + v * v;
                    const int radius = t.own ? 7 : t.selected ? 6 : 4;
                    if (d <= radius * radius)
                        put(t.x + u, d > (radius - 1) * (radius - 1)   ? black
                                     : d > (radius - 2) * (radius - 2) ? white
                                     : t.own || t.selected             ? t.color()
                                                                       : MapPixels::palette[MapPixels::Pin]);
                    continue;
                }
                // Rotate the scan point into a unit hull's coordinate system.
                // The scanline loop only uses integer arithmetic.
                const int along = u * t.dx + v * t.dy;
                const int across = std::abs(v * t.dx - u * t.dy);
                const int nose = (t.own ? 12 : 9) * 256;
                const int side = (nose - along) * 2 / 5 - across;
                const int stern = along + (t.own ? 7 : 6) * 256;
                const int edge = std::min(side, stern);
                if (t.own) {
                    if (edge >= -255)
                        put(t.x + u, edge < 0 ? white : black);
                } else if (edge >= -150) {
                    put(t.x + u, edge < 90 ? black : edge < 355 ? white : t.color());
                }
            }
        }
        for (int i = 0; i < count; ++i) {
            const auto &t = targets[i];
            const int j = y - t.tagY;
            if (!t.tagWidth || j < 0 || j >= 14)
                continue;
            int x = t.tagX;
            for (int k = 0; k < t.tagWidth; ++k)
                put(x + k, k < 3 ? t.color() : black);
            if (!j || j == 13)
                continue;
            x += 5;
            for (auto *s = t.name; *s; ++s) {
                const auto &glyph = carto::glyphs[*s - 32];
                for (int k = 0; k < glyph[0]; ++k)
                    if (glyph[j] & (1u << k))
                        put(x + k, white);
                x += glyph[0];
            }
        }
    }
};
} // namespace flipctl
