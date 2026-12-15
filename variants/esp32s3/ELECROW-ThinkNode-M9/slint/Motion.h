#pragma once

#include "GeoView.h"

namespace flipctl
{
// Volatile course over ground. PositionLite deliberately drops these fields.
// Only a position report may advance the clock, never a UI refresh or chat.
struct Motion {
    static constexpr int unknown = -1;
    static constexpr uint32_t localLifetime = 15000, peerLifetime = 180000;
    uint32_t received = 0;
    int32_t lat = 0, lon = 0;
    int16_t course = unknown;
    uint16_t speed = 0;
    uint8_t precision = 0;
    bool estimated = false, stopped = false;

    bool fresh(uint32_t now, bool own) const { return now - received < (own ? localLifetime : peerLifetime); }
    bool moving(uint32_t now, bool own) const { return course != unknown && fresh(now, own); }

    // M9 and Meshtastic GPS.cpp encode track in 1e-5 degrees and speed in km/h.
    template <class Fix> void observe(const Fix &p, uint32_t now, bool own)
    {
        if ((!p.latitude_i && !p.longitude_i) || !geo::valid(p.latitude_i, p.longitude_i)) {
            if (own)
                *this = {};
            return;
        }
        const uint32_t dt = now - received;
        const auto bits = uint8_t(p.precision_bits && p.precision_bits <= 32 ? p.precision_bits : 32);
        const auto previous = *this;
        *this = {};
        received = now;
        lat = p.latitude_i;
        lon = p.longitude_i;
        precision = bits;

        // A reported stop wins over both GPS jitter and an old COG.
        stopped = p.has_ground_speed && p.ground_speed < 2;
        if (stopped || (p.has_ground_speed && p.ground_speed > 1000))
            return;
        if (p.has_ground_track && p.ground_track < 36000000 && p.has_ground_speed) {
            course = ((p.ground_track + 50000) / 100000) % 360;
            speed = p.ground_speed;
            return;
        }

        // Two recent fixes can establish movement when a peer omits optional
        // fields. Ignore coarse position cells, jumps, duplicate fixes and noise.
        if (previous.precision != bits || bits < 24 || dt < 500 || dt > (own ? localLifetime : peerLifetime))
            return;
        const double east = std::remainder(double(lon) - previous.lon, 3600000000.0) *
                            std::cos(lat * (geo::pi / 1800000000.0));
        const double north = double(lat) - previous.lat;
        const double meters = std::hypot(east, north) * 0.01113195;
        const double kmh = meters * 3600 / dt;
        if (meters < (own ? 6 : 12) || kmh < 2 || kmh > 300)
            return;
        course = p.has_ground_track && p.ground_track < 36000000
                     ? ((p.ground_track + 50000) / 100000) % 360
                     : (int(std::lround(std::atan2(east, north) * 180 / geo::pi)) + 360) % 360;
        speed = p.has_ground_speed ? p.ground_speed : uint16_t(std::lround(kmh));
        estimated = true;
    }
};
} // namespace flipctl
