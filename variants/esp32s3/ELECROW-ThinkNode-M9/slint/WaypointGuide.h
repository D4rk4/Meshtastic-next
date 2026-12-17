#pragma once

#include "GeoView.h"

namespace flipctl::waypoint
{
struct Coordinates {
    int32_t latitude, longitude;
};

struct Measurement {
    double distanceMeters = 0;
    double bearingDegrees = 0;
};

inline Coordinates coordinates(geo::Point point)
{
    const double x = point.x - std::floor(point.x);
    const double y = std::clamp(point.y, 0.0, 1.0);
    return {int32_t(std::lround(std::atan(std::sinh(geo::pi * (1 - 2 * y))) * 1800000000.0 / geo::pi)),
            int32_t(std::lround((x - 0.5) * 3600000000.0))};
}

inline bool measure(int32_t fromLat, int32_t fromLon, int32_t toLat, int32_t toLon, Measurement &out)
{
    if (!geo::valid(fromLat, fromLon) || !geo::valid(toLat, toLon))
        return false;
    constexpr double radians = geo::pi / 1800000000.0;
    constexpr double earthRadius = 6371000.0;
    const double a = fromLat * radians, b = toLat * radians;
    const double lon = std::remainder((double(toLon) - fromLon) * radians, 2 * geo::pi);
    const double sinLat = std::sin((b - a) / 2), sinLon = std::sin(lon / 2);
    const double haversine = std::clamp(sinLat * sinLat + std::cos(a) * std::cos(b) * sinLon * sinLon, 0.0, 1.0);
    out.distanceMeters = 2 * earthRadius * std::atan2(std::sqrt(haversine), std::sqrt(1 - haversine));
    const double bearing =
        std::atan2(std::sin(lon) * std::cos(b), std::cos(a) * std::sin(b) - std::sin(a) * std::cos(b) * std::cos(lon));
    out.bearingDegrees = haversine == 0 ? 0 : std::fmod(bearing * 180 / geo::pi + 360, 360);
    return true;
}
} // namespace flipctl::waypoint
