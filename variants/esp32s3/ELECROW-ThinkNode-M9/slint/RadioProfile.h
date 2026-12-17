#pragma once
#include <array>
#include <cstdint>
#include <limits>

namespace flipctl
{
struct RadioProfile {
    uint32_t hopLimit = 0, bandwidth = 0, spreadFactor = 0, codingRate = 0;
    int32_t txPower = 0;
    bool usePreset = true, ignoreMqtt = false, configOkToMqtt = false, boostedGain = false, boostedSupported = false;
    int32_t minPower = -17, maxPower = 22;
    uint64_t revision = 0;
};

struct PositionProfile {
    bool smartEnabled = false, fixed = false, gpsAvailable = false;
    uint32_t smartDistance = 0, smartInterval = 0, broadcastInterval = 0, gpsInterval = 0, gpsMode = 0, flags = 0;
    uint32_t minSmartInterval = 0, minBroadcastInterval = 0;
    uint64_t revision = 0;
};

namespace radio_profile
{
inline constexpr uint32_t positionFlagMask = 0x3ff;
inline constexpr uint32_t maxValue = std::numeric_limits<int32_t>::max();
inline constexpr std::array<uint32_t, 4> bandwidthCodes{62, 125, 250, 500};

inline uint64_t mix(uint64_t hash, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) {
        hash = (hash ^ uint8_t(value)) * 1099511628211ULL;
        value >>= 8;
    }
    return hash;
}
inline uint64_t revision(const RadioProfile &p, uint32_t region, uint32_t preset)
{
    uint64_t hash = 1469598103934665603ULL;
    for (uint32_t value : {p.hopLimit, p.bandwidth, p.spreadFactor, p.codingRate, uint32_t(p.txPower), uint32_t(p.usePreset),
                           uint32_t(p.ignoreMqtt), uint32_t(p.configOkToMqtt), uint32_t(p.boostedGain),
                           uint32_t(p.boostedSupported), uint32_t(p.minPower), uint32_t(p.maxPower), region, preset})
        hash = mix(hash, value);
    return hash;
}
inline uint64_t revision(const PositionProfile &p)
{
    uint64_t hash = 1469598103934665603ULL;
    for (uint32_t value :
         {uint32_t(p.smartEnabled), uint32_t(p.fixed), uint32_t(p.gpsAvailable), p.smartDistance, p.smartInterval,
          p.broadcastInterval, p.gpsInterval, p.gpsMode, p.flags, p.minSmartInterval, p.minBroadcastInterval})
        hash = mix(hash, value);
    return hash;
}

inline bool bandwidth(uint32_t value)
{
    for (auto allowed : bandwidthCodes)
        if (value == allowed)
            return true;
    return false;
}
inline bool sameRadio(const RadioProfile &a, const RadioProfile &b)
{
    return a.hopLimit == b.hopLimit && a.bandwidth == b.bandwidth && a.spreadFactor == b.spreadFactor &&
           a.codingRate == b.codingRate && a.txPower == b.txPower && a.usePreset == b.usePreset && a.ignoreMqtt == b.ignoreMqtt &&
           a.configOkToMqtt == b.configOkToMqtt && a.boostedGain == b.boostedGain;
}
inline bool samePosition(const PositionProfile &a, const PositionProfile &b)
{
    return a.smartEnabled == b.smartEnabled && a.smartDistance == b.smartDistance && a.smartInterval == b.smartInterval &&
           a.broadcastInterval == b.broadcastInterval && a.gpsInterval == b.gpsInterval && a.gpsMode == b.gpsMode &&
           ((a.flags ^ b.flags) & positionFlagMask) == 0;
}
inline bool validRadio(const RadioProfile &value, const RadioProfile &before, int32_t minPower, int32_t maxPower,
                       bool boostedSupported)
{
    if (value.hopLimit != before.hopLimit && value.hopLimit > 7)
        return false;
    if (value.txPower != before.txPower && value.txPower != 0 && (value.txPower < minPower || value.txPower > maxPower))
        return false;
    if (value.boostedGain != before.boostedGain && !boostedSupported)
        return false;
    if (!value.usePreset && (!bandwidth(value.bandwidth) || value.spreadFactor < 5 || value.spreadFactor > 12 ||
                             value.codingRate < 4 || value.codingRate > 8))
        return false;
    if (value.usePreset && value.codingRate != before.codingRate && value.codingRate != 0 &&
        (value.codingRate < 4 || value.codingRate > 8))
        return false;
    return true;
}
inline bool validPosition(const PositionProfile &value, const PositionProfile &before, uint32_t minSmart, uint32_t minBroadcast)
{
    if ((value.smartDistance != before.smartDistance && value.smartDistance > maxValue) ||
        ((value.smartInterval != before.smartInterval || (value.smartEnabled && !before.smartEnabled)) &&
         (value.smartInterval > maxValue || (value.smartInterval && value.smartInterval < minSmart))) ||
        (value.broadcastInterval != before.broadcastInterval &&
         (value.broadcastInterval > maxValue || (value.broadcastInterval && value.broadcastInterval < minBroadcast))) ||
        (value.gpsInterval != before.gpsInterval && value.gpsInterval > maxValue) ||
        (value.gpsMode != before.gpsMode && value.gpsMode > 2))
        return false;
    return true;
}
template <class Lora>
bool mergeRadio(const RadioProfile &value, const RadioProfile &before, int32_t minPower, int32_t maxPower, bool boostedSupported,
                Lora &candidate)
{
    if (!validRadio(value, before, minPower, maxPower, boostedSupported))
        return false;
    candidate.hop_limit = value.hopLimit;
    candidate.tx_power = static_cast<int8_t>(value.txPower);
    candidate.use_preset = value.usePreset;
    if (!value.usePreset) {
        candidate.bandwidth = static_cast<uint16_t>(value.bandwidth);
        candidate.spread_factor = value.spreadFactor;
        candidate.coding_rate = static_cast<uint8_t>(value.codingRate);
    } else if (value.codingRate != before.codingRate) {
        candidate.coding_rate = static_cast<uint8_t>(value.codingRate);
    }
    candidate.ignore_mqtt = value.ignoreMqtt;
    candidate.config_ok_to_mqtt = value.configOkToMqtt;
    if (boostedSupported)
        candidate.sx126x_rx_boosted_gain = value.boostedGain;
    return true;
}
template <class Position>
bool mergePosition(const PositionProfile &value, const PositionProfile &before, uint32_t minSmart, uint32_t minBroadcast,
                   Position &candidate)
{
    if (!validPosition(value, before, minSmart, minBroadcast))
        return false;
    candidate.position_broadcast_smart_enabled = value.smartEnabled;
    candidate.broadcast_smart_minimum_distance = value.smartDistance;
    candidate.broadcast_smart_minimum_interval_secs = value.smartInterval;
    candidate.position_broadcast_secs = value.broadcastInterval;
    candidate.gps_update_interval = value.gpsInterval;
    candidate.gps_mode = static_cast<decltype(candidate.gps_mode)>(value.gpsMode);
    candidate.position_flags = (candidate.position_flags & ~positionFlagMask) | (value.flags & positionFlagMask);
    return true;
}
} // namespace radio_profile
} // namespace flipctl
