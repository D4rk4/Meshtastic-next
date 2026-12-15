#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace flipctl::geo
{
// Normalized Web Mercator coordinates. Longitude wraps, latitude stops at the poles of the projection.
struct Point {
    double x, y;
};
struct Pixel {
    int x, y;
};

constexpr double pi = 3.14159265358979323846;
constexpr int width = 320, height = 181;

inline bool valid(int32_t lat, int32_t lon)
{
    return lat >= -900000000 && lat <= 900000000 && lon >= -1800000000 && lon <= 1800000000;
}

inline Point project(int32_t lat, int32_t lon)
{
    const double rad = std::clamp(lat * 1e-7, -85.05112878, 85.05112878) * pi / 180;
    return {0.5 + lon / 3600000000.0, std::clamp(0.5 - std::asinh(std::tan(rad)) / (2 * pi), 0.0, 1.0)};
}

class View
{
    Point center{0.5, 0.5};
    int level = 13;
    bool centered = false;

    double world() const { return double(256U << level); }

  public:
    Point origin() const { return center; }
    int zoom() const { return level; }
    int left() const { return int(std::lround(center.x * world())) - width / 2; }
    int top() const { return int(std::lround(center.y * world())) - height / 2; }
    void setZoom(int z) { level = std::clamp(z, 1, 19); }
    bool ready() const { return centered; }
    void focus(Point p)
    {
        center = p;
        centered = true;
    }
    void pan(int dx, int dy)
    {
        center.x += dx / world();
        center.x -= std::floor(center.x);
        center.y = std::clamp(center.y + dy / world(), 0.0, 1.0);
    }
    Pixel pixel(Point p) const
    {
        const double dx = std::remainder(p.x - center.x, 1.0);
        return {width / 2 + int(std::lround(dx * world())), height / 2 + int(std::lround((p.y - center.y) * world()))};
    }
    double metersPerPixel() const { return 40075016.686 / (world() * std::cosh(pi * (1 - 2 * center.y))); }
    int gridX() const { return (width / 2 - int(std::lround(center.x * world()))) & 31; }
    int gridY() const { return (height / 2 - int(std::lround(center.y * world()))) & 31; }
};
} // namespace flipctl::geo
