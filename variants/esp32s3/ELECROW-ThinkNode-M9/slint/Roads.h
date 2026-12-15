#pragma once
#include "Cartography.h"
#include <array>

namespace flipctl::carto
{
// A bounded, screen-space index of visible road segments. It lives with the
// SD map so the moving position can query the same geometry without file I/O.
class Roads
{
  public:
    struct Name {
        uint32_t id;
        char text[44];
        bool major;
    };
    struct Segment {
        int16_t x, y, u, v;
        uint8_t name;
        int dx() const { return u - x; }
        int dy() const { return v - y; }
        int span() const { return dx()*dx() + dy()*dy(); }
    };

  private:
    std::array<Name, 36> names{};
    std::array<Segment, 180> segments{};
    unsigned count = 0, used = 0;

    static bool clip(P &a, P &b)
    {
        if (std::max(a.x,b.x) < 0 || std::min(a.x,b.x) >= 320 ||
            std::max(a.y,b.y) < 0 || std::min(a.y,b.y) >= 181)
            return false;
        auto trim = [](P &p, const P &q) {
            if (p.x < 0 || p.x > 319) {
                const int edge = std::clamp(p.x, 0, 319);
                if (q.x == p.x)
                    return false;
                p.y += int(int64_t(q.y - p.y) * (edge - p.x) / (q.x - p.x));
                p.x = edge;
            }
            if (p.y < 0 || p.y > 180) {
                const int edge = std::clamp(p.y, 0, 180);
                if (q.y == p.y || (q.y < 0 && p.y < 0) || (q.y > 180 && p.y > 180))
                    return false;
                p.x += int(int64_t(q.x - p.x) * (edge - p.y) / (q.y - p.y));
                p.y = edge;
            }
            return p.x >= 0 && p.x < 320;
        };
        return trim(a,b) && trim(b,a) && (a.x != b.x || a.y != b.y);
    }

    // Join almost collinear fragments split at junctions or IMG boundaries.
    static bool extend(Segment &s, P a, P b)
    {
        const int dx = s.dx(), dy = s.dy();
        const int tolerance = 2 * std::max(std::abs(dx), std::abs(dy));
        const auto side = [&](P p) { return std::abs((p.x-s.x)*dy - (p.y-s.y)*dx); };
        if (side(a) > tolerance || side(b) > tolerance)
            return false;
        const auto along = [&](P p) { return (p.x-s.x)*dx + (p.y-s.y)*dy; };
        if (along(a) > along(b))
            std::swap(a,b);
        const int len = s.span(), start = along(a), end = along(b);
        if (start > len + 2*tolerance || end < -2*tolerance)
            return false;
        if (start < 0) { s.x = a.x; s.y = a.y; }
        if (end > len) { s.u = b.x; s.v = b.y; }
        return true;
    }

  public:
    void clear() { count = used = 0; }

    template <class Read> void add(P a, P b, uint32_t id, bool major, Read read)
    {
        if (!id || !clip(a,b))
            return;
        // Streets are rendered first. Keep space for the main roads.
        unsigned index = 0;
        while (index < used && names[index].id != id)
            ++index;
        if (index == used) {
            if (used >= (major ? names.size() : 12))
                return;
            auto &name = names[used];
            name.id = id;
            name.major = major;
            if (!read(name.text, sizeof(name.text)))
                return;
            ++used;
        }
        for (unsigned i = count; i; --i)
            if (segments[i-1].name == index && extend(segments[i-1], a, b))
                return;
        if (count < (major ? segments.size() : 60))
            segments[count++] = {int16_t(a.x), int16_t(a.y), int16_t(b.x), int16_t(b.y), uint8_t(index)};
    }

    template <class Emit> void forEach(Emit emit) const
    {
        for (unsigned n = 0; n < used; ++n) {
            const Segment *best = nullptr;
            for (unsigned i = 0; i < count; ++i) {
                const auto &s = segments[i];
                if (s.name == n && (!best || s.span() > best->span()))
                    best = &s;
            }
            if (best)
                emit(names[n], *best);
        }
    }

    const char *nearest(P p, int course, double metersPerPixel) const
    {
        if (unsigned(p.x) >= 320 || unsigned(p.y) >= 181 || metersPerPixel > 16)
            return nullptr;
        const float angle = course * float(geo::pi / 180);
        const float east = std::sin(angle), south = -std::cos(angle);
        const float radius = std::clamp(16.f / float(metersPerPixel), 2.f, 8.f);
        float best = radius*radius;
        const char *result = nullptr;
        for (unsigned i = 0; i < count; ++i) {
            const auto &s = segments[i];
            const float dx = s.dx(), dy = s.dy(), len = s.span();
            const float cross = east*dy - south*dx;
            if (!len || cross*cross > 0.5f*len)
                continue;
            const float u = p.x-s.x, v = p.y-s.y;
            const float t = std::clamp((u*dx + v*dy)/len, 0.f, 1.f);
            const float x = u-t*dx, y = v-t*dy;
            const float distance = x*x + y*y + 4*cross*cross/len;
            if (distance < best) {
                best = distance;
                result = names[s.name].text;
            }
        }
        return result;
    }
};
static_assert(sizeof(Roads) <= 4096);

// Accept a conventional route reference at the start of an IMG label.
// A street such as "13. jula" must never turn into a numbered highway.
inline unsigned routePrefix(const char *text)
{
    unsigned n = 0;
    while (n < 2 && text[n] >= 'A' && text[n] <= 'Z')
        ++n;
    if (!n)
        return 0;
    if (text[n] == '-')
        ++n;
    unsigned first = n;
    while (n < first + 4 && text[n] >= '0' && text[n] <= '9')
        ++n;
    if (first == n)
        return 0;
    if (text[n] == '.' && text[n+1] >= '0' && text[n+1] <= '9')
        n += 2;
    else if (text[n] >= 'A' && text[n] <= 'Z')
        ++n;
    return !text[n] || text[n] == ' ' ? n : 0;
}

inline void shield(C &out, int x, int y, const char *ref)
{
    const int w = width(ref) + 6;
    for (int j = 0; j < 15; ++j)
        for (int i = 0; i < w; ++i)
            out.put(x+i, y+j, (i && j && i < w-1 && j < 14) ? C::Paper : C::Ink);
    label(out, x+3, y+2, ref, C::Ink, C::Paper);
}

// Rotate a label with a Q8 baseline. Four samples close gaps in thin
// strokes. Only the text strip is sampled, not the entire bounding box.
inline void roadText(C &out, int x, int y, int dx, int dy, const char *text)
{
    const int w = width(text);
    if (!w || w > 160)
        return;
    uint16_t columns[160]{};
    unsigned k = 0;
    for (auto *s = text; *s; ++s) {
        if (*s < 32 || *s > 126)
            continue;
        const auto &g = glyphs[*s-32];
        for (int i = 0; i < g[0]; ++i, ++k)
            for (int j = 0; j < 12; ++j)
                if (g[j+1] & (1u << i))
                    columns[k] |= 1u << j;
    }
    const int halfX = (w*std::abs(dx) + 12*std::abs(dy))/512 + 2;
    const int halfY = (w*std::abs(dy) + 12*std::abs(dx))/512 + 2;
    const auto sample = [&](int a, int b) {
        const int i = a >> 8, j = b >> 8;
        return unsigned(i) < unsigned(w) && unsigned(j) < 12 && (columns[i] & (1u << j));
    };
    const int a = (dx+dy)/4, b = (dx-dy)/4;
    for (int pass = 0; pass <= 1; ++pass)
        for (int v = -halfY; v <= halfY; ++v)
            for (int u = -halfX; u <= halfX; ++u) {
                const int i = u*dx + v*dy + w*128, j = v*dx - u*dy + 6*256;
                if (i < -128 || i > w*256 + 128 || j < -128 || j > 12*256 + 128)
                    continue;
                const int hits = sample(i+a,j+b) + sample(i-a,j-b) + sample(i+b,j-a) + sample(i-b,j+a);
                if (!hits)
                    continue;
                if (pass)
                    out.put(x+u, y+v, hits >= 2 ? C::Ink : C::Street);
                else
                    for (int row = -1; row <= 1; ++row)
                        for (int col = -1; col <= 1; ++col)
                            out.put(x+u+col, y+v+row, C::Land);
            }
}
} // namespace flipctl::carto
