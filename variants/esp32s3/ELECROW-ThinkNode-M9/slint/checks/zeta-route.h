#pragma once
#include "fleet-demo.h"
#include <algorithm>

namespace demo
{
// Simulation only. Simplified centerlines from the Virpazar OSM extract
// (R-15, M-2, Zeta station access). © OpenStreetMap contributors, ODbL 1.0.
// The first and last samples are the town and station coordinates.
struct ZetaRoute {
    struct Location { int32_t lat, lon; };
    static constexpr Location waypoints[] = {
        {422462724, 190906057}, {422463478, 190908753}, {422465553, 190906029},
        {422468694, 190903876}, {422471193, 190896902}, {422480087, 190903842},
        {422485657, 190910102}, {422490244, 190917036}, {422507607, 190953943},
        {422511012, 190959924}, {422517359, 190966782}, {422523450, 190970292},
        {422529843, 190971740}, {422536871, 190970935}, {422541695, 190969031},
        {422580841, 190949056}, {422587953, 190946050}, {422594918, 190944429},
        {422601966, 190944247}, {422607584, 190945159}, {422627539, 190952719},
        {422632734, 190955754}, {422639508, 190963043}, {422642761, 190968785},
        {422644426, 190973024}, {422650470, 191000372}, {422653008, 191006195},
        {422661277, 191019377}, {422664144, 191025068}, {422666468, 191032088},
        {422668008, 191041848}, {422668462, 191048533}, {422668093, 191053534},
        {422664960, 191063941}, {422661497, 191069667}, {422652504, 191078653},
        {422650771, 191082260}, {422650379, 191087920}, {422652080, 191093735},
        {422654108, 191096604}, {422666870, 191110462}, {422669398, 191114154},
        {422721041, 191224753}, {422724566, 191230322}, {422727366, 191233901},
        {422732163, 191238305}, {422740690, 191242795}, {422756149, 191248965},
        {422762900, 191252756}, {422768958, 191257734}, {422774327, 191264742},
        {422778328, 191272273}, {422781614, 191281144}, {422790787, 191324283},
        {422792875, 191331407}, {422799446, 191349025}, {422804672, 191361301},
        {422816676, 191384205}, {422822982, 191394653}, {422906521, 191515186},
        {422948263, 191577299}, {422949920, 191578084}, {422956160, 191587172},
        {422956258, 191585740},
    };

    std::array<double, std::size(waypoints)> distance{};

    ZetaRoute()
    {
        for (size_t i = 1; i < distance.size(); ++i) {
            const auto &a = waypoints[i-1], &b = waypoints[i];
            const double east = (b.lon-a.lon) * std::cos((a.lat+b.lat)*flipctl::geo::pi/3600000000.);
            distance[i] = distance[i-1] + std::hypot(east, double(b.lat-a.lat))*0.01113195;
        }
    }

    Location at(double meters) const
    {
        if (meters <= 0)
            return waypoints[0];
        if (meters >= distance.back())
            return waypoints[distance.size()-1];
        const size_t i = std::upper_bound(distance.begin(), distance.end(), meters) - distance.begin();
        const double t = (meters-distance[i-1]) / (distance[i]-distance[i-1]);
        const auto &a = waypoints[i-1], &b = waypoints[i];
        return {int32_t(std::lround(a.lat + t*(b.lat-a.lat))), int32_t(std::lround(a.lon + t*(b.lon-a.lon)))};
    }

    // One position every two simulated seconds, slowing at either end.
    static constexpr int frames = 300;
    Fix fix(int frame) const
    {
        const double t = double(frame) / (frames - 1);
        const double meters = distance.back() * (t - .63 * std::sin(2*flipctl::geo::pi*t)/(2*flipctl::geo::pi));
        const auto p = at(meters), a = at(meters-15), b = at(meters+15);
        const double east = (b.lon-a.lon) * std::cos(p.lat * flipctl::geo::pi/1800000000.);
        const double bearing = std::atan2(east, double(b.lat-a.lat)) * 180/flipctl::geo::pi;
        const double speed = frame == frames-1 ? 0 : distance.back() / (2*(frames-1)) * (1 - .63*std::cos(2*flipctl::geo::pi*t));
        return {p.lat, p.lon, uint32_t(std::lround((bearing+360)*100000)) % 36000000, uint32_t(std::lround(speed*3.6))};
    }
};
} // namespace demo
