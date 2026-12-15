#pragma once

#include <cstdint>
#include <cstddef>
#include <array>
#include <span>

namespace flipctl
{
struct Mask {
    unsigned width, height, stride;
    const uint8_t *data;
};
using Icon = std::span<const Mask>;

namespace icons
{
template <unsigned W, unsigned H, unsigned Stride, size_t N> constexpr auto frames(const uint8_t (&pixels)[N])
{
    static_assert(Stride >= W && N % (Stride * H) == 0);
    std::array<Mask, N / (Stride * H)> result{};
    for (size_t i = 0; i < result.size(); ++i)
        result[i] = {W, H, Stride, pixels + i * Stride * H};
    return result;
}

#include "icons/flipctl-apps.inc"
#include "icons/flipctl-slint.inc"

// M9-specific channel states and the filter checkmark have no matching FlipCTL asset.
struct LocalMask {
    alignas(4) uint8_t pixels[14 * 16]{};
    constexpr LocalMask(std::array<uint16_t, 14> rows)
    {
        for (size_t y = 0; y < rows.size(); ++y)
            for (unsigned x = 0; x < 14; ++x)
                pixels[16 * y + x] = rows[y] & (0x2000U >> x) ? 255 : 0;
    }
};

inline constexpr LocalMask lockMask({0x03c0, 0x07e0, 0x0c30, 0x0c30, 0x0c30, 0x0c30, 0x1ff8, 0x300c, 0x318c, 0x318c, 0x318c,
                                     0x300c, 0x1ff8, 0});
inline constexpr LocalMask openMask({0x03c0, 0x07e0, 0x0c30, 0x0c30, 0x0c00, 0x0c00, 0x1ff8, 0x300c, 0x318c, 0x318c, 0x318c,
                                     0x300c, 0x1ff8, 0});
inline constexpr LocalMask keyMask({0, 0, 0, 0x0f00, 0x1f80, 0x30c0, 0x30ff, 0x30ff, 0x30db, 0x1f83, 0x0f00, 0, 0, 0});
inline constexpr LocalMask checkMask({0, 0, 0, 0x0006, 0x000e, 0x001c, 0x0038, 0x3070, 0x38e0, 0x1dc0, 0x0f80, 0x0700, 0, 0});
inline constexpr auto Lock = frames<14, 14, 16>(lockMask.pixels);
inline constexpr auto OpenLock = frames<14, 14, 16>(openMask.pixels);
inline constexpr auto Key = frames<14, 14, 16>(keyMask.pixels);
inline constexpr auto Check = frames<14, 14, 16>(checkMask.pixels);
} // namespace icons

} // namespace flipctl
