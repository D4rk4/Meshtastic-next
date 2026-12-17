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
    bool tracking = false;
    bool changed = true;
    bool manualPan = false;

    double world() const { return double(256U << level); }

  public:
    Point origin() const { return center; }
    int zoom() const { return level; }
    int left() const { return int(std::lround(center.x * world())) - width / 2; }
    int top() const { return int(std::lround(center.y * world())) - height / 2; }
    void setZoom(int z)
    {
        const int next = std::clamp(z, 1, 19);
        changed |= next != level;
        level = next;
    }
    bool takeChange()
    {
        const bool redraw = changed;
        changed = false;
        return redraw;
    }
    bool following() const { return tracking; }
    bool panned() const { return manualPan; }
    void follow()
    {
        changed |= !tracking;
        tracking = true;
        manualPan = false;
    }
    void fix(Point p)
    {
        if (!tracking)
            return;
        // Keep subpixel movement relative to the last rendered center. A long
        // sequence of tiny fixes must eventually move the map by a full pixel.
        const Pixel at = pixel(p);
        if (centered && at.x == width / 2 && at.y == height / 2)
            return;
        center = p;
        centered = changed = true;
    }
    bool ready() const { return centered; }
    void focus(Point p)
    {
        center = p;
        centered = changed = true;
        tracking = false;
        manualPan = false;
    }
    void pan(int dx, int dy)
    {
        if (!dx && !dy)
            return;
        const double x = center.x, y = center.y;
        tracking = false;
        centered = changed = true;
        center.x += dx / world();
        center.x -= std::floor(center.x);
        center.y = std::clamp(center.y + dy / world(), 0.0, 1.0);
        manualPan |= std::remainder(center.x - x, 1.0) != 0 || center.y != y;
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
