#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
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

inline constexpr LocalMask starMask({0, 0x0180, 0x0180, 0x03c0, 0x03c0, 0x3ffc, 0x1ff8, 0x0ff0, 0x07e0, 0x07e0, 0x0e70, 0x0c30,
                                     0x0810, 0});
inline constexpr LocalMask tempMask({0x0380, 0x0440, 0x0458, 0x0440, 0x0558, 0x0540, 0x0558, 0x0540, 0x0920, 0x0ba0, 0x0ba0,
                                     0x0920, 0x0440, 0x0380});
inline constexpr LocalMask dropMask({0, 0x0180, 0x0180, 0x0240, 0x0420, 0x0420, 0x0810, 0x1008, 0x1408, 0x1408, 0x1210, 0x0c30,
                                     0x03c0, 0});
inline constexpr LocalMask peakMask({0, 0, 0, 0x0200, 0x0500, 0x08a0, 0x1050, 0x0ad0, 0x1128, 0x2024, 0x3ffc, 0, 0, 0});
inline constexpr LocalMask unreadChatMask({0x0180, 0x0180, 0x07e0, 0x1ff8, 0x2004, 0x2924, 0x2924, 0x2004, 0x1ff8, 0x0180, 0x0300,
                                           0, 0, 0});
inline constexpr auto unreadChatFrame = frames<14, 14, 16>(unreadChatMask.pixels);
inline constexpr std::array<Mask, 2> UnreadChat{Chat[0], unreadChatFrame[0]};
inline constexpr auto Star = frames<14, 14, 16>(starMask.pixels);
inline constexpr auto Temperature = frames<14, 14, 16>(tempMask.pixels);
inline constexpr auto Humidity = frames<14, 14, 16>(dropMask.pixels);
inline constexpr auto Peak = frames<14, 14, 16>(peakMask.pixels);
inline constexpr LocalMask ownerMask({0x03c0, 0x0660, 0x0c30, 0x0c30, 0x0c30, 0x0660, 0x03c0, 0, 0x07e0, 0x0c30, 0x1818, 0x1008,
                                      0x1ff8, 0});
inline constexpr LocalMask restartMask({0, 0x03e0, 0x0ff8, 0x1c1c, 0x180c, 0x3000, 0x3000, 0x3000, 0x300c, 0x181c, 0x0c3c, 0x07fc,
                                        0x01fc, 0});
inline constexpr LocalMask bluetoothMask({0x0100, 0x0180, 0x0140, 0x0920, 0x0510, 0x0320, 0x01c0, 0x01c0, 0x0320, 0x0510, 0x0920,
                                          0x0140, 0x0180, 0x0100});
inline constexpr LocalMask ejectMask({0, 0x0180, 0x03c0, 0x07e0, 0x0ff0, 0x1ff8, 0x3ffc, 0, 0, 0x3ffc, 0x3ffc, 0, 0, 0});
inline constexpr auto Owner = frames<14, 14, 16>(ownerMask.pixels);
inline constexpr auto Restart = frames<14, 14, 16>(restartMask.pixels);
inline constexpr auto Bluetooth = frames<14, 14, 16>(bluetoothMask.pixels);
inline constexpr auto Eject = frames<14, 14, 16>(ejectMask.pixels);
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
