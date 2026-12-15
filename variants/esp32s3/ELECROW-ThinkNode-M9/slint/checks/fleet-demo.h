#pragma once
#include "../GeoView.h"
#include <array>
#include <cmath>

namespace demo
{
// Synthetic GPS fixes on road loops in the Podgorica extract. Waypoints
// are Web Mercator pixel offsets for the simulator's fixed Z14 viewport.
using Point = flipctl::geo::Point;
struct Fix {
    int32_t latitude_i, longitude_i;
    uint32_t ground_track, ground_speed;
    bool has_ground_track = true, has_ground_speed = true;
    unsigned precision_bits = 32;
};

struct Loop {
    std::array<Point, 4> corners;
    double phase;
    static Point mix(Point a, Point b, double t)
    {
        return {a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t};
    }
    Point position(double frame) const
    {
        const double at = std::fmod((frame + phase + 180) / 45., 4.);
        const auto i = unsigned(at);
        const double f = at - i;
        const auto a = corners[i], b = corners[(i+1)%4];
        // Round each turn using a quadratic arc tangent to both streets.
        constexpr double turn = .15;
        if (f >= turn && f < 1-turn)
            return mix(a, b, f);
        const unsigned k = (i + (f >= turn)) % 4;
        const auto p = corners[k];
        const double t = (f < turn ? f + turn : f - 1 + turn) / (2 * turn);
        return mix(mix(mix(p, corners[(k+3)%4], turn), p, t), mix(p, mix(p, corners[(k+1)%4], turn), t), t);
    }
    Fix fix(const flipctl::geo::View &view, double frame, double rate = 1) const
    {
        const auto p = position(frame), a = position(frame - .5), b = position(frame + .5);
        return fromPixels(view, p, a, b, rate);
    }
    static Fix fromPixels(const flipctl::geo::View &view, Point p, Point a, Point b, double rate)
    {
        const double dx = b.x - a.x, dy = b.y - a.y;
        const auto center = view.origin();
        const double world = double(256U << view.zoom());
        const double lat = std::atan(std::sinh((.5 - center.y - (p.y-90)/world) * 2 * flipctl::geo::pi));
        const double lon = center.x - .5 + (p.x-160)/world;
        const double angle = std::atan2(dx, -dy) * 180 / flipctl::geo::pi;
        return {int32_t(std::lround(lat * 1800000000. / flipctl::geo::pi)), int32_t(std::lround(lon * 3600000000.)),
                uint32_t(std::lround((angle + 360) * 100000)) % 36000000,
                uint32_t(std::lround(rate * std::hypot(dx, dy) * view.metersPerPixel() * 3.6))};
    }
};

constexpr Loop routes[] = {
    {{{{104,98}, {133,31}, {182,50}, {155,118}}}, 24}, // Millennium and Blaža Jovanovića bridges
    {{{{29,69}, {72,86}, {56,124}, {16,100}}}, 9},
    {{{{182,50}, {155,118}, {228,147}, {255,80}}}, 20}
};

// Virpazar, Z14. Follow the bends of M-2 and R-15 from the OSM extract.
// A third vehicle travels north on M-2 ahead of the M9.
inline Fix virpazar(const flipctl::geo::View &view, int frame, int vehicle)
{
    static constexpr Point highway[] = {{70,163},{77,162},{84,164},{90,160},{98,152},{114,144},
        {129,122},{146,91},{159,69},{172,48},{182,39},{212,20},{229,9},{241,-4}};
    static constexpr Point regional[] = {{249,175},{242,158},{224,133},{218,122},{203,107},
        {195,99},{185,92},{181,85},{169,78},{165,72},{159,69}};
    const auto at = [vehicle](double t) {
        const auto *path = vehicle == 1 ? regional : highway;
        const unsigned n = vehicle == 1 ? std::size(regional) : std::size(highway);
        double distance = vehicle == 0 ? 3 + t * 1.15 : vehicle == 1 ? 12 + t * .58 : 221 - t * 1.03;
        for (unsigned i = 1; i < n; ++i) {
            const auto a = path[i-1], b = path[i];
            const double length = std::hypot(b.x-a.x,b.y-a.y);
            if (distance <= length)
                return Loop::mix(a,b,distance/length);
            distance -= length;
        }
        return path[n-1];
    };
    return Loop::fromPixels(view, at(frame), at(frame-2), at(frame+2), .25);
}
} // namespace demo
