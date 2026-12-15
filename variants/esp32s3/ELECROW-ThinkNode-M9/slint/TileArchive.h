#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

// PMTiles v3, https://github.com/protomaps/PMTiles/blob/main/spec/v3/spec.md
namespace flipctl::tiles
{
inline uint64_t tileId(unsigned zoom, uint32_t x, uint32_t y)
{
    const uint32_t n = 1U << zoom;
    uint64_t id = (uint64_t(n) * n - 1) / 3;
    for (uint32_t s = n / 2; s; s >>= 1) {
        const unsigned rx = !!(x & s), ry = !!(y & s);
        id += uint64_t(s) * s * ((3 * rx) ^ ry);
        if (!ry) {
            if (rx) {
                x = n - 1 - x;
                y = n - 1 - y;
            }
            std::swap(x, y);
        }
    }
    return id;
}

inline uint64_t little(const uint8_t *p, unsigned bytes)
{
    uint64_t n = 0;
    while (bytes)
        n = (n << 8) | p[--bytes];
    return n;
}

struct Span {
    uint64_t offset, length;
    bool contains(Span child) const { return child.offset <= length && child.length <= length - child.offset; }
};

// Each column is encoded separately. Select a single entry in constant space.
inline bool locate(const uint8_t *data, size_t size, uint64_t wanted, Span &entry, bool &leaf)
{
    size_t i = 0;
    auto read = [&](uint64_t &v) {
        v = 0;
        for (unsigned shift = 0; i < size && shift <= 63; shift += 7) {
            const uint8_t b = data[i++];
            if (shift == 63 && b > 1)
                return false;
            v |= uint64_t(b & 127) << shift;
            if (!(b & 128))
                return true;
        }
        return false;
    };
    uint64_t n, id = 0, index = UINT64_MAX, delta, start = 0;
    if (!read(n) || !n || n > size / 4)
        return false;
    for (uint64_t k = 0; k < n; ++k) {
        if (!read(delta) || delta > UINT64_MAX - id)
            return false;
        id += delta;
        if (id <= wanted) {
            index = k;
            start = id;
        }
    }
    if (index == UINT64_MAX)
        return false;
    for (uint64_t k = 0; k < n; ++k) {
        uint64_t run;
        if (!read(run))
            return false;
        if (k == index) {
            leaf = !run;
            if (run && wanted - start >= run)
                return false;
        }
    }
    const size_t lengths = i;
    for (uint64_t k = 0; k < n; ++k)
        if (!read(delta) || !delta)
            return false;
    size_t offsets = i;
    i = lengths;
    uint64_t end = 0;
    for (uint64_t k = 0; k <= index; ++k) {
        if (!read(entry.length))
            return false;
        std::swap(i, offsets);
        if (!read(delta) || (!delta && !k))
            return false;
        std::swap(i, offsets);
        entry.offset = delta ? delta - 1 : end;
        if (entry.length > UINT64_MAX - entry.offset)
            return false;
        end = entry.offset + entry.length;
    }
    return true;
}
} // namespace flipctl::tiles
