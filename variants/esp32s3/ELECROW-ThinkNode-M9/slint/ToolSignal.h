#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace flipctl::tools
{
inline constexpr uint32_t signalLifetimeMs = 60 * 60 * 1000;

inline bool directSignal(bool radio, bool hasRssi, int hopsAway)
{
    return radio && hasRssi && hopsAway == 0;
}

inline bool freshSignal(bool valid, uint32_t at, uint32_t now)
{
    return valid && uint32_t(now - at) < signalLifetimeMs;
}

inline unsigned signalPercent(int rssi, float snr)
{
    const auto r = std::clamp(rssi, -125, -25) + 125;
    if (!std::isfinite(snr))
        snr = -18.0f;
    const auto s = std::clamp(snr, -18.0f, 8.0f);
    return unsigned((2 * r + int((s + 18.0f) * 100.0f / 26.0f)) / 3);
}
} // namespace flipctl::tools
