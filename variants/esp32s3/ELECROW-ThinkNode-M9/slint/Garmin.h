#pragma once
#include "Roads.h"
#include "Symbols.h"
#include "TerrainCache.h"
#include <array>
#ifdef ARCH_ESP32
#include <esp_heap_caps.h>
#endif
#include <memory>
#include <new>

// Classic unlocked IMG output from mkgmap with one contiguous TRE/RGN/LBL
// family, 8-bit labels, no routing index and standard (non-extended) types.
// The SD adapter and the simulator use the same bounded random-access reader.
namespace flipctl::carto
{
struct Source {
    virtual uint32_t size() const = 0;
    virtual bool read(uint32_t offset, uint8_t *dst, size_t count) = 0;
};

// Six drawing layers and successive GPS fixes revisit the same subdivisions.
// Reuse up to 64 KiB while the file is open. If PSRAM is depleted, fall back
// to the renderer’s small read buffers.
class PageCache final : public Source
{
    static constexpr unsigned slots = 32, chunk = 2048;
    Source *source;
    const Source *owners[slots]{};
    uint32_t offsets[slots]{};
    unsigned used = 0;
    uint32_t accessed[slots]{}, clock = 0;
    uint8_t *bytes;
    uint32_t lookups = 0, hits = 0;

  public:
    explicit PageCache(Source &s) : source(&s)
    {
#ifdef ARCH_ESP32
        bytes = static_cast<uint8_t *>(heap_caps_malloc(slots * chunk, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
        bytes = static_cast<uint8_t *>(std::malloc(slots * chunk));
#endif
    }
    ~PageCache()
    {
#ifdef ARCH_ESP32
        heap_caps_free(bytes);
#else
        std::free(bytes);
#endif
    }
    PageCache(const PageCache &) = delete;
    PageCache &operator=(const PageCache &) = delete;
    uint32_t requests() const { return lookups; }
    uint32_t cacheHits() const { return hits; }
    void bind(Source &next) { source = &next; }
    uint32_t size() const override { return source->size(); }
    bool read(uint32_t pos, uint8_t *dst, size_t count) override
    {
        if (pos > size() || count > size() - pos)
            return false;
        ++lookups;
        const uint32_t base = pos & ~(chunk - 1);
        if (!bytes || pos - base + count > chunk)
            return source->read(pos, dst, count);
        unsigned i = 0;
        while (i < used && (offsets[i] != base || owners[i] != source))
            ++i;
        if (i == used) {
            if (used == slots) {
                // Evict the least recently used page as the camera travels.
                i = std::min_element(accessed, accessed + slots) - accessed;
            }
            owners[i] = nullptr;
            if (!source->read(base, bytes + i * chunk, std::min<uint32_t>(chunk, size() - base)))
                return false;
            owners[i] = source;
            offsets[i] = base;
            if (used < slots)
                ++used;
        } else {
            ++hits;
        }
        accessed[i] = ++clock;
        memcpy(dst, bytes + i * chunk + (pos - base), count);
        return true;
    }
};

enum class Background { Land, Ocean, Overlay };

// Parsed once per open file. The section offsets are independent of zoom.
struct ImgIndex {
    struct Section {
        uint32_t start = 0, length = 0;
    };
    Section tre, rgn, lbl, poiNames;
    unsigned multiplier = 1;
    struct Window {
        std::array<uint16_t, 128> ids{};
        unsigned count = 0;
        int zoom = 0;
        double x = 0, bottom = 0, top = 0;
    } window;
};

class Garmin : private ImgIndex
{
    Source &file;
    C *target = nullptr;
    const geo::View &view;
    ImgIndex *index;
    struct Cache {
        uint8_t bytes[1024];
        uint32_t base = UINT32_MAX;
    } cache[3];
    bool good = true;
    unsigned budget = 2000000;
    bool world = false, overview = false;
    int cx = 0, cy = 0, unit = 1, wrap = 0;
    double xScale = 1, yScale = 1, mapX = 0, mapY = 0, south = 0, north = 0;
    std::array<P, 512> points;
    Roads *roads = nullptr;
    int patternX = 0, patternY = 0;
    TerrainCache::Clip clip;
    enum class Style : uint8_t { Text, Street, Shield, Icon };
    struct Caption {
        int16_t x, y, w, h; // centered bounding box in screen pixels
        uint8_t rank;
        Style style;
        int16_t dx = 256, dy = 0;
        const Symbol *poi = nullptr;
        char text[44]{};
    };
    Caption labels[48]{};
    unsigned used = 0;

    uint32_t get(const Section &s, uint32_t offset, unsigned n)
    {
        if (!good || budget < n || offset > s.length || n > s.length - offset) {
            good = false;
            return 0;
        }
        budget -= n;
        auto &page = cache[&s == &tre ? 0 : &s == &rgn ? 1 : 2];
        uint32_t value = 0;
        for (unsigned i = 0; i < n; ++i) {
            const uint32_t pos = s.start + offset + i;
            const uint32_t base = pos & ~1023u;
            if (page.base != base) {
                if (!file.read(base, page.bytes, std::min<uint32_t>(1024, file.size() - base))) {
                    good = false;
                    return 0;
                }
                page.base = base;
            }
            value |= uint32_t(page.bytes[pos - base]) << (8 * i);
        }
        return value;
    }

    bool directory()
    {
        if (index && index->tre.length) {
            static_cast<ImgIndex &>(*this) = *index;
            return true;
        }
        uint8_t b[512];
        if (file.size() < 1024 || !file.read(0, b, sizeof(b)) || b[0] || memcmp(b + 16, "DSKIMG", 6))
            return false;
        const unsigned exponent = b[97] + b[98];
        if (exponent < 9 || exponent > 20 || !b[64])
            return false;
        const uint32_t block = 1u << exponent;
        uint32_t limit = std::min<uint32_t>(file.size(), 1024 * 1024);
        char family[8]{};
        for (uint32_t off = b[64] * 512; off + 512 <= limit; off += 512) {
            if (!file.read(off, b, sizeof(b)) || b[0] != 1)
                break;
            const uint32_t length = uint32_t(b[12]) | uint32_t(b[13]) << 8 | uint32_t(b[14]) << 16 | uint32_t(b[15]) << 24;
            if (b[16]) {
                if (!b[17])
                    limit = std::min(limit, length);
                continue;
            }
            Section *s = !memcmp(b + 9, "TRE", 3)   ? &tre
                         : !memcmp(b + 9, "RGN", 3) ? &rgn
                         : !memcmp(b + 9, "LBL", 3) ? &lbl
                                                    : nullptr;
            if (!s)
                continue;
            if (!family[0])
                memcpy(family, b + 1, 8);
            if (memcmp(family, b + 1, 8))
                return false;
            const uint64_t start = uint64_t(b[32] + 256 * b[33]) * block;
            if (!b[17]) {
                if (start + length > file.size() || s->length)
                    return false;
                *s = {uint32_t(start), length};
            }
            for (unsigned j = 0; j < 240; ++j) {
                const uint64_t at = uint64_t(240 * b[17] + j) * block;
                if (at >= s->length)
                    break;
                if (uint64_t(b[32 + j * 2] + 256 * b[33 + j * 2]) * block != s->start + at)
                    return false;
            }
        }
        if (!tre.length || !rgn.length || !lbl.length || get(tre, 13, 1) || get(lbl, 30, 1) != 9)
            return false;
        auto skip = [&](Section &s) {
            const unsigned start = get(s, 21, 4), size = get(s, 25, 4);
            if (start > s.length || size > s.length - start)
                return false;
            s.start += start;
            s.length = size;
            return true;
        };
        // The classic mkgmap LBL header points to POI properties at 0x57.
        if (lbl.length >= 96 && get(lbl, 0, 2) >= 96 && !get(lbl, 95, 1)) {
            const auto offset = get(lbl, 87, 4), length = get(lbl, 91, 4);
            if (offset <= lbl.length && length <= lbl.length - offset)
                poiNames = {lbl.start + offset, length};
        }
        const auto shift = get(lbl, 29, 1);
        if (shift > 8)
            return false;
        multiplier = 1u << shift;
        if (!skip(lbl) || !skip(rgn) || !good)
            return false;
        if (index)
            *index = *this;
        return true;
    }

    P project(int x, int y) const
    {
        const int px = 160 + int(std::round((x + wrap - mapX) * xScale));
        if (world && view.zoom() < 9) {
            constexpr float limit = 1.4844222f;
            const float rad = std::clamp(y * float(2 * geo::pi / 16777216), -limit, limit);
            const double northing = 0.5 - std::asinh(std::tan(rad)) / (2 * geo::pi);
            // Round ties consistently on either side of the viewport when panning.
            const int py = 90 + int(std::floor((northing - view.origin().y) * (256U << view.zoom()) + 0.5));
            // The final scanline of a filled polygon is exclusive.
            return {px, py + (rad == -limit)};
        }
        return {px, 90 - int(std::round((y - mapY) * yScale))};
    }

    bool readName(uint32_t id, char *text, size_t capacity)
    {
        if (!id || id >= lbl.length / multiplier)
            return false;
        size_t n = 0;
        for (uint32_t i = id * multiplier; i < lbl.length && n + 1 < capacity; ++i) {
            const unsigned c = get(lbl, i, 1);
            if (!c)
                break;
            if (c >= 32 && c < 127)
                text[n++] = char(c);
        }
        text[n] = 0;
        return n > 0;
    }

    bool place(const Caption &c)
    {
        const int x = c.x - c.w / 2, y = c.y - c.h / 2;
        if (x < 2 || y < 2 || x + c.w > 318 || y + c.h > 179 || (x < 30 && y < 32) || (x < 75 && y + c.h > 156))
            return false;
        // Leave the tracked position visible. Labels can try a different anchor.
        if (view.following() && c.style != Style::Icon && x < 173 && x + c.w > 147 && y < 103 && y + c.h > 77)
            return false;
        auto collision = [&](const Caption &l) {
            return 2 * std::abs(c.x - l.x) < c.w + l.w + 5 && 2 * std::abs(c.y - l.y) < c.h + l.h + 5;
        };
        for (unsigned i = 0; i < used; ++i) {
            const auto &l = labels[i];
            if (c.poi && l.poi) {
                const int gap =
                    c.poi == l.poi ? std::max(28, 84 - (view.zoom() - 12) * 12) : std::max(15, 34 - (view.zoom() - 12) * 5);
                if (std::abs(c.x - l.x) < gap && std::abs(c.y - l.y) < gap && c.rank <= l.rank)
                    return false;
            }
            if (c.text[0] && l.style == c.style && !strcmp(l.text, c.text))
                return false;
            if (collision(l) && c.rank <= l.rank)
                return false;
        }
        for (unsigned i = 0; i < used;)
            if (collision(labels[i]))
                labels[i] = labels[--used];
            else
                ++i;
        if (used == std::size(labels))
            return false;
        labels[used++] = c;
        return true;
    }

    void caption(P p, uint32_t id, unsigned rank)
    {
        if (p.x < 0 || p.x >= 320 || p.y < 0 || p.y >= 181)
            return;
        Caption c{int16_t(p.x), int16_t(p.y), 0, 13, uint8_t(rank), Style::Text};
        if (!readName(id, c.text, sizeof(c.text)))
            return;
        c.w = width(c.text);
        if (c.w > 146 || !c.w)
            return;
        c.x = std::clamp(p.x, 3 + c.w / 2, 316 - c.w / 2);
        if (rank == 10)
            c.y += view.zoom() >= 16 ? 31 : -11;
        if (!place(c) && rank >= 6) {
            c.y += rank == 10 ? (view.zoom() >= 16 ? -56 : 46) : 24;
            place(c);
        }
    }

    void roadCaption(const Roads::Name &name, const Roads::Segment &s)
    {
        const int ref = routePrefix(name.text);
        const int x = (s.x + s.u) / 2, y = (s.y + s.v) / 2;
        if (ref) {
            Caption c{int16_t(x), int16_t(y), 0, 15, 8, Style::Shield};
            memcpy(c.text, name.text, ref);
            c.w = width(c.text) + 6;
            for (int step : {0, 1, -1}) {
                c.x = x + step * s.dx() / 3;
                c.y = y + step * s.dy() / 3;
                if (place(c))
                    break;
            }
        }
        if (view.zoom() < (name.major ? 13 : 15) || s.span() < 24 * 24)
            return;
        const char *text = name.text + ref;
        while (*text == ' ')
            ++text;
        if (!strncmp(text, "Bulevar ", 8))
            text += 8;
        if (!strncmp(text, "Ulica ", 6))
            text += 6;
        if (!*text)
            return;
        Caption c{0, 0, 0, 0, uint8_t(name.major ? 7 : 4), Style::Street};
        for (size_t i = 0; text[i] && i + 1 < sizeof(c.text); ++i)
            c.text[i] = text[i] >= 'a' && text[i] <= 'z' ? text[i] - 32 : text[i];
        const float span = std::sqrt(float(s.span()));
        int w = width(c.text);
        // Keep the useful surname when the complete name will not fit the road.
        while (w > 134 || w > span * 1.35f) {
            const auto *space = strchr(c.text, ' ');
            if (!space || !space[1])
                return;
            memmove(c.text, space + 1, strlen(space + 1) + 1);
            w = width(c.text);
        }
        if (w < 20)
            return;
        const float unit = (s.dx() < 0 || (!s.dx() && s.dy() > 0) ? -256.f : 256.f) / span;
        c.dx = std::lround(s.dx() * unit);
        c.dy = std::lround(s.dy() * unit);
        c.w = (std::abs(c.dx) * w + std::abs(c.dy) * 12) / 256 + 3;
        c.h = (std::abs(c.dy) * w + std::abs(c.dx) * 12) / 256 + 3;
        for (int step : {0, 1, -1})
            for (int offset : {-11, 11}) {
                c.x = x - c.dy * offset / 256 + step * s.dx() / 5;
                c.y = y + c.dx * offset / 256 + step * s.dy() / 5;
                if (place(c))
                    return;
            }
    }

    void drawLabels(C &out)
    {
        if (roads)
            roads->forEach([&](const auto &name, const auto &s) { roadCaption(name, s); });
        for (unsigned k = 0; k < used; ++k) {
            const auto &l = labels[k];
            switch (l.style) {
            case Style::Shield:
                shield(out, l.x - l.w / 2, l.y - 7, l.text);
                break;
            case Style::Street:
                roadText(out, l.x, l.y, l.dx, l.dy, l.text);
                break;
            case Style::Icon:
                icon(out, {l.x, l.y}, *l.poi);
                break;
            case Style::Text:
                label(out, l.x - l.w / 2, l.y - 6, l.text, l.rank == 5 ? C::Pointer : C::Ink, l.rank == 10 ? C::Paper : C::Land);
                break;
            }
        }
    }

    void polygon(int count, unsigned type)
    {
        auto &out = *target;
        int ymin = 181, ymax = 0, xmin = 320, xmax = 0;
        for (int i = 0; i < count; ++i) {
            xmin = std::min(xmin, points[i].x);
            xmax = std::max(xmax, points[i].x);
            ymin = std::min(ymin, points[i].y);
            ymax = std::max(ymax, points[i].y);
        }
        if (xmax <= clip.left || xmin >= clip.right)
            return;
        const bool solid = type == 0x4b || type == 0x3c || type == 0x50 || type == 0x17 || type == 0x1c || type == 0x0c;
        for (int y = std::max(clip.top, ymin); y < std::min(clip.bottom, ymax); ++y) {
            int cuts[512], n = 0;
            for (int i = 0, j = count - 1; i < count; j = i++) {
                const auto a = points[j], b = points[i];
                if ((a.y > y) != (b.y > y))
                    cuts[n++] = a.x + int(int64_t(y - a.y) * (b.x - a.x) / (b.y - a.y));
            }
            std::sort(cuts, cuts + n);
            for (int i = 1; i < n; i += 2) {
                const int start = std::max(clip.left, cuts[i - 1]), end = std::min(clip.right, cuts[i]);
                if (solid && start < end)
                    out.fill(start, end, y, surface(type, 0, 0));
                else
                    for (int x = start; x < end; ++x)
                        out.put(x, y, surface(type, patternX + x, patternY + y));
            }
        }
    }

    struct Bits {
        Garmin &map;
        uint32_t pos, end;
        unsigned remaining() const { return end - pos; }
        int read(unsigned n)
        {
            if (n > remaining()) {
                map.good = false;
                return 0;
            }
            const auto value = map.get(map.rgn, pos / 8, (pos % 8 + n + 7) / 8) >> (pos % 8);
            pos += n;
            return int(value & ((1u << n) - 1));
        }
        struct Axis {
            unsigned bits;
            int sign;
        };
        Axis axis(unsigned base)
        {
            const int sign = read(1) ? (read(1) ? -1 : 1) : 0;
            return {2 + (base < 10 ? base : 2 * base - 9) + !sign, sign};
        }
        int delta(Axis a)
        {
            int value = read(a.bits);
            if (a.sign)
                return a.sign * value;
            const int top = 1 << (a.bits - 1);
            int total = 0;
            while (value == top && map.good) {
                if (total > 0x1000000) {
                    map.good = false;
                    return 0;
                }
                total += top - 1;
                value = read(a.bits);
            }
            return value < top ? total + value : value - 2 * top - total;
        }
    };

    // Complete each layer across all visible subdivisions. A later road
    // segment must never draw a casing over an already filled junction.
    enum class Layer { Land, Areas, Terrain, Casing, Streets, Arteries, Places };

    // Standard RGN objects have a start point followed by bit-packed deltas
    // in the coordinates of the selected TRE level.
    void shapes(uint32_t pos, uint32_t end, Layer layer)
    {
        auto &out = *target;
        const bool polygonLayer = layer == Layer::Areas || layer == Layer::Land;
        while (good && pos + 10 <= end) {
            const unsigned header = get(rgn, pos, 1), type = header & (polygonLayer ? 127 : 63);
            const auto name = get(rgn, pos + 1, 3);
            int64_t x = cx + int16_t(get(rgn, pos + 4, 2)) * unit;
            int64_t y = cy + int16_t(get(rgn, pos + 6, 2)) * unit;
            const unsigned bytes = header & 128 ? 2 : 1;
            const auto len = get(rgn, pos + 8, bytes), base = get(rgn, pos + 8 + bytes, 1);
            pos += 9 + bytes;
            if (pos > end || len > end - pos || !len) {
                good = false;
                return;
            }
            Bits bits{*this, pos * 8, (pos + len) * 8};
            pos += len;
            const bool road = type >= 1 && type <= 4;
            const bool street = type == 6;
            const bool detail = view.zoom() >= 15;
            if ((polygonLayer && (layer == Layer::Land) != (type == 0x4b)) || (layer == Layer::Terrain && (road || street)) ||
                (layer == Layer::Casing && !road && !(street && detail)) || (layer == Layer::Streets && !street) ||
                (layer == Layer::Arteries && !road))
                continue;
            auto ax = bits.axis(base & 15), ay = bits.axis(base >> 4);
            const unsigned extra = (name >> 22) & 1;
            if (extra)
                bits.read(1);
            int count = 0;
            for (;;) {
                if (std::abs(x) > 8388608 || std::abs(y) > 4194304 || count == int(points.size()))
                    break;
                points[count++] = project(int(x), int(y));
                if (!good || bits.remaining() < ax.bits + ay.bits + extra)
                    break;
                x += int64_t(bits.delta(ax)) * unit;
                y += int64_t(bits.delta(ay)) * unit;
                if (extra)
                    bits.read(1);
            }
            if (polygonLayer) {
                if (layer == Layer::Land || surface(type, 0, 0) != C::Land) {
                    polygon(count, type);
                    if (type == 0x3c && count && !(name & 0x800000))
                        caption(points[count / 2], name & 0x3fffff, 5);
                }
                continue;
            }
            const bool river = type == 0x1f || type == 0x18;
            const int radius = overview ? 0 : road ? (detail && type < 4 ? 2 : 1) : (river && type == 0x1f ? 1 : 0);
            const uint8_t ink = river          ? C::Lake
                                : type == 0x14 ? C::Rock
                                : road         ? (type < 3 ? C::Highway : C::Major)
                                : type == 0x16 ? C::Grid
                                               : C::Paper;
            int longest = 0;
            P anchor{};
            for (int i = 1; i < count; ++i) {
                const auto a = points[i - 1], b = points[i];
                if (std::max(std::abs(a.x - b.x), std::abs(a.y - b.y)) > 4096)
                    continue;
                if (layer == Layer::Casing) {
                    line(out, a, b, C::Street, radius + 1);
                    continue;
                }
                line(out, a, b, ink, radius);
                if (!overview && roads && (road || (street && detail)) && !(name & 0x800000))
                    roads->add(a, b, name & 0x3fffff, road,
                               [&](char *dst, size_t length) { return readName(name & 0x3fffff, dst, length); });
                const int span = std::abs(a.x - b.x) + std::abs(a.y - b.y);
                const P mid{(a.x + b.x) / 2, (a.y + b.y) / 2};
                if (span > longest && mid.x > 25 && mid.x < 295 && mid.y > 24 && mid.y < 169) {
                    anchor = mid;
                    longest = span;
                }
            }
            if (river && !(name & 0x800000) && longest > 18)
                caption({anchor.x, anchor.y - 9}, name & 0x3fffff, 5);
        }
    }

    void places(unsigned pos, unsigned end)
    {
        while (good && pos + 8 <= end) {
            const auto type = get(rgn, pos, 1), name = get(rgn, pos + 1, 3);
            const P pt = project(cx + int16_t(get(rgn, pos + 4, 2)) * unit, cy + int16_t(get(rgn, pos + 6, 2)) * unit);
            pos += 8;
            const unsigned sub = name & 0x800000 ? get(rgn, pos++, 1) : 0;
            if (pt.x < 5 || pt.x > 314 || pt.y < 5 || pt.y > 175)
                continue;
            if (type <= 0x11 && !(name & 0x400000)) {
                if (type == 3 || view.zoom() >= 12)
                    caption({pt.x, pt.y - 12}, name & 0x3fffff, type == 3 ? 10 : 4);
            } else if (const auto *poi = symbol((type << 8) | sub); poi && view.zoom() >= poi->zoom) {
                Caption c{int16_t(pt.x), int16_t(pt.y), 13, 13, poi->priority, Style::Icon};
                c.poi = poi;
                place(c);
                if (poi->code == 0x2f08) {
                    // A nearby icon (e.g. drinking water) may win the icon slot.
                    // Keep the station name independently above the tracks.
                    uint32_t id = name & 0x3fffff;
                    if (name & 0x400000) {
                        if (id + 3 > poiNames.length)
                            continue;
                        id = get(poiNames, id, 3) & 0x3fffff;
                    }
                    caption({pt.x, pt.y - 23}, id, 9);
                }
            }
        }
    }

    // Keep a compact shortlist for the remaining layers. A crowded view
    // falls back to scanning all entries, never dropping geometry.
    bool intersects(uint32_t dir, double pad = 0)
    {
        auto signed24 = [](uint32_t v) { return int(v ^ 0x800000) - 0x800000; };
        cx = signed24(get(tre, dir + 4, 3));
        cy = signed24(get(tre, dir + 7, 3));
        const int w = (get(tre, dir + 10, 2) & 32767) * unit, h = get(tre, dir + 12, 2) * unit;
        wrap = cx - mapX > 8388608 ? -16777216 : cx - mapX < -8388608 ? 16777216 : 0;
        return std::abs(cx + wrap - mapX) <= w + (164 + pad) / xScale && cy + h >= south - pad / yScale &&
               cy - h <= north + pad / yScale;
    }

    void selectVisible(uint32_t dir, unsigned stride, unsigned count)
    {
        constexpr double margin = 64;
        if (window.zoom == view.zoom() && std::abs(mapX - window.x) <= margin / xScale && south >= window.bottom &&
            north <= window.top)
            return;
        window.count = 0;
        window.x = mapX;
        window.bottom = south - margin / yScale;
        window.top = north + margin / yScale;
        for (unsigned i = 0; good && i < count; ++i, dir += stride) {
            if (!intersects(dir, margin))
                continue;
            if (window.count == window.ids.size()) {
                window.count = count;
                break;
            }
            window.ids[window.count++] = i;
        }
        window.zoom = view.zoom();
        if (index && good)
            index->window = window;
    }

    void paint(uint32_t firstDir, unsigned stride, Layer layer)
    {
        for (unsigned i = 0; good && i < window.count; ++i) {
            const uint32_t dir = firstDir + stride * (window.count > window.ids.size() ? i : window.ids[i]);
            unsigned mask = get(tre, dir + 3, 1) >> 4;
            if (!mask || !intersects(dir))
                continue;
            const auto start = get(tre, dir, 3), end = get(tre, dir + stride, 3);
            if (end > rgn.length || end <= start)
                continue;
            uint32_t section[5] = {end, end, end, end, end};
            unsigned head = start;
            int first = -1;
            for (int k = 0; k < 4; ++k)
                if (mask & (1u << k)) {
                    if (first < 0) {
                        first = k;
                    } else {
                        section[k] = start + get(rgn, head, 2);
                        head += 2;
                    }
                }
            section[first] = head;
            for (int k = 3; k >= 0; --k) {
                if (!(mask & (1u << k)))
                    section[k] = section[k + 1];
                if (section[k] > section[k + 1] || section[k] < head) {
                    good = false;
                    return;
                }
            }
            if (layer == Layer::Places)
                places(head, section[2]);
            else if (layer == Layer::Areas || layer == Layer::Land)
                shapes(section[3], section[4], layer);
            else
                shapes(section[2], section[3], layer);
        }
    }

  public:
    Garmin(Source &source, const geo::View &camera, ImgIndex *cached = nullptr) : file(source), view(camera), index(cached) {}
    struct Bounds {
        geo::Point nw, se;
        bool contains(geo::Point p) const { return p.x >= nw.x && p.x <= se.x && p.y >= nw.y && p.y <= se.y; }
        enum class Coverage { None, Partial, Full };
        Coverage coverage(const geo::View &camera) const
        {
            const auto center = camera.origin();
            const double dx = std::abs(std::remainder(center.x - midpoint().x, 1.0)) - (se.x - nw.x) / 2;
            const double dy = std::abs(center.y - midpoint().y) - (se.y - nw.y) / 2;
            const double span = double(256U << camera.zoom());
            if (dx * span >= geo::width / 2.0 || dy * span >= geo::height / 2.0)
                return Coverage::None;
            if (dx * span <= -geo::width / 2.0 && dy * span <= -geo::height / 2.0)
                return Coverage::Full;
            return Coverage::Partial;
        }

        geo::Point midpoint() const { return {(nw.x + se.x) / 2, (nw.y + se.y) / 2}; }
    };

    bool bounds(Bounds &area)
    {
        if (!directory())
            return false;
        auto coord = [&](unsigned i) {
            const int v = int(get(tre, i, 3) ^ 0x800000) - 0x800000;
            return int32_t(std::lround(v * (3600000000.0 / 16777216)));
        };
        const auto n = coord(21), e = coord(24), s = coord(27), w = coord(30);
        if (!good || n <= s || e <= w || !geo::valid(n, e) || !geo::valid(s, w))
            return false;
        area = {geo::project(n, w), geo::project(s, e)};
        return true;
    }

    bool render(C &out, Roads *index, Background background = Background::Land, TerrainCache *terrain = nullptr)
    {
        world = background == Background::Ocean;
        overview = view.zoom() < 12;
        target = &out;
        roads = index;
        if (roads)
            roads->clear();
        patternX = view.left();
        patternY = view.top();
        if (!directory())
            return false;
        constexpr double units = 16777216.0;
        const auto center = view.origin();
        const double lat = std::atan(std::sinh((0.5 - center.y) * 2 * geo::pi));
        mapX = (center.x - 0.5) * units;
        mapY = lat * units / (2 * geo::pi);
        xScale = std::ldexp(1.0, view.zoom() - 16);
        yScale = xScale / std::cos(lat);
        south = mapY - 94 / yScale;
        north = mapY + 94 / yScale;
        if (world && view.zoom() < 9) {
            const auto latitude = [](double y) { return std::atan(std::sinh((0.5 - y) * 2 * geo::pi)) * units / (2 * geo::pi); };
            south = latitude(center.y + 94.0 / (256U << view.zoom()));
            north = latitude(center.y - 94.0 / (256U << view.zoom()));
        }
        const auto levels = get(tre, 33, 4), size = get(tre, 37, 4);
        auto dir = get(tre, 41, 4);
        if (size > 64 || size % 4)
            return false;
        for (unsigned i = 0; good && i < size; i += 4) {
            const auto bits = get(tre, levels + i + 1, 1), count = get(tre, levels + i + 2, 2);
            const unsigned stride = i + 4 == size ? 14 : 16;
            if (bits < 12 || bits > 24 || count > 8192)
                return false;
            if (!(get(tre, levels + i, 1) & 128) && (bits >= unsigned(view.zoom() + 8) || stride == 14)) {
                unit = 1 << (24 - bits);
                selectVisible(dir, stride, count);
                if (background != Background::Overlay)
                    memset(out.packed, (world ? C::Water : C::Land) * 0x11, sizeof(out.packed));
                if (terrain)
                    clip = terrain->restore(out, view, world);
                if (world)
                    paint(dir, stride, Layer::Land);
                paint(dir, stride, Layer::Areas);
                if (terrain && good)
                    terrain->remember(out, view, world);
                paint(dir, stride, Layer::Terrain);
                if (!world) {
                    if (!overview) {
                        paint(dir, stride, Layer::Casing);
                        paint(dir, stride, Layer::Streets);
                    }
                    paint(dir, stride, Layer::Arteries);
                }
                paint(dir, stride, Layer::Places);
                drawLabels(out);
                return good;
            }
            dir += stride * count;
        }
        return false;
    }
};

inline bool renderCached(PageCache &pages, C &out, const geo::View &view, Roads *roads, Background background = Background::Land,
                         ImgIndex *index = nullptr)
{
    std::unique_ptr<Garmin> reader(new (std::nothrow) Garmin(pages, view, index));
    return reader && reader->render(out, roads, background);
}

inline bool renderImg(Source &file, C &out, const geo::View &view, Roads *roads)
{
    PageCache pages(file);
    return renderCached(pages, out, view, roads);
}
} // namespace flipctl::carto
