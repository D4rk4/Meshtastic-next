#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>

namespace flipctl
{
namespace share_detail
{
inline void wipe(void *data, size_t length)
{
    auto *p = static_cast<volatile uint8_t *>(data);
    while (length--)
        *p++ = 0;
}

template <class T> struct Scratch {
    T value{};
    ~Scratch() { wipe(&value, sizeof(value)); }
    Scratch() = default;
    Scratch(const Scratch &) = delete;
    Scratch &operator=(const Scratch &) = delete;
};

inline bool url(char *out, size_t capacity, std::string_view prefix, const uint8_t *input, size_t length)
{
    if (!out || !capacity)
        return false;
    out[0] = 0;
    if ((!input && length) || length / 3 > (std::numeric_limits<size_t>::max() - 3) / 4)
        return false;
    const size_t encoded = (length / 3) * 4 + (length % 3 ? length % 3 + 1 : 0);
    if (prefix.size() >= capacity || encoded >= capacity - prefix.size())
        return false;
    if (!prefix.empty())
        std::memcpy(out, prefix.data(), prefix.size());
    size_t pos = prefix.size();
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    for (size_t i = 0; i < length; i += 3) {
        const uint32_t v = (uint32_t(input[i]) << 16) | (i + 1 < length ? uint32_t(input[i + 1]) << 8 : 0) |
                           (i + 2 < length ? uint32_t(input[i + 2]) : 0);
        out[pos++] = alphabet[(v >> 18) & 63];
        out[pos++] = alphabet[(v >> 12) & 63];
        if (i + 1 < length)
            out[pos++] = alphabet[(v >> 6) & 63];
        if (i + 2 < length)
            out[pos++] = alphabet[v & 63];
    }
    out[pos] = 0;
    return true;
}
} // namespace share_detail

class ShareQr
{
    static constexpr unsigned quiet = 4;
    static constexpr unsigned maxSide = 57;
    uint8_t matrix[(maxSide * maxSide + 7) / 8]{};
    uint8_t side = 0;

  public:
    ShareQr() = default;
    ~ShareQr() { clear(); }
    ShareQr(const ShareQr &) = delete;
    ShareQr &operator=(const ShareQr &) = delete;

    void clear()
    {
        share_detail::wipe(matrix, sizeof(matrix));
        side = 0;
    }
    bool set(unsigned size, const uint8_t *packed, size_t bytes)
    {
        clear();
        if (!packed || size < 21 || size > maxSide || (size - 17) % 4 || bytes != (size * size + 7) / 8)
            return false;
        std::memcpy(matrix, packed, bytes);
        side = uint8_t(size);
        return true;
    }
    unsigned size() const { return side ? side + 2 * quiet : 0; }
    bool dark(unsigned x, unsigned y) const
    {
        if (!side || x < quiet || y < quiet || x >= side + quiet || y >= side + quiet)
            return false;
        const unsigned bit = (y - quiet) * side + x - quiet;
        return matrix[bit / 8] & (0x80u >> (bit % 8));
    }
};
} // namespace flipctl
