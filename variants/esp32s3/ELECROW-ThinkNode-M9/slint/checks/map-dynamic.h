// Compare the LCD's incremental updates with a cold map and freshly composed
// overlay while positions, camera, coverage and media availability change.
#pragma once

#include "../Fleet.h"
#include "../MapSet.h"
#include "../WaypointGuide.h"
#include "fleet-demo.h"
#include <cstdio>
#include <memory>
#include <new>

namespace map_dynamic
{
using namespace flipctl;

struct Result {
    bool passed = false;
    const char *error = nullptr;
    unsigned seed = 0, step = 0, x = 0, y = 0;
    uint16_t actual = 0, expected = 0;
    unsigned frames = 0, detailed = 0, world = 0, mediaFailures = 0;
};

struct Empty final : carto::Source {
    uint32_t size() const override { return 0; }
    bool read(uint32_t, uint8_t *, size_t) override { return false; }
};

struct Media final : carto::Source {
    carto::Source &source;
    int remaining = -1;
    unsigned failures = 0;
    explicit Media(carto::Source &source) : source(source) {}
    uint32_t size() const override { return source.size(); }
    bool read(uint32_t offset, uint8_t *data, size_t count) override
    {
        if (!remaining) {
            ++failures;
            return false;
        }
        if (remaining > 0)
            --remaining;
        return source.read(offset, data, count);
    }
};

class Scenario
{
    struct Road {
        uint32_t id;
        char name[44];
        int16_t x, y, u, v;
        bool major;
    };
    carto::Source &world, &detail;
    Media media;
    Empty empty;
    std::unique_ptr<carto::MapSet> maps;
    carto::Roads roads, coldRoads;
    MapPixels map{}, shadow{}, expectedMap{};
    Raster raster{}, reference{};
    Fleet fleet, freshFleet;
    std::array<Road, 36> actualRoads{}, expectedRoads{};
    NodeStore::Records nodes;
    geo::View camera, route;
    uint16_t lcd[geo::height][geo::width]{};
    uint32_t random, now = UINT32_MAX - 90000;
    uint32_t focus = 0;
    geo::Point destination{};
    bool waypoint = false, guide = false, atlas = false, filter = false, first = true;
    Result result;

    unsigned pick(unsigned n)
    {
        random = random * 1664525u + 1013904223u;
        return (random >> 8) % n;
    }

    bool require(bool condition, const char *error)
    {
        if (!condition && !result.error)
            result.error = error;
        return condition;
    }

    geo::Point at(int x, int y) const
    {
        const double scale = double(256U << camera.zoom());
        const auto center = camera.origin();
        return {center.x + (x - geo::width / 2) / scale, center.y + (y - geo::height / 2) / scale};
    }

    void place(uint32_t id, int x, int y)
    {
        const auto p = waypoint::coordinates(at(x, y));
        auto &node = nodes[id];
        node.id = id;
        node.position.latitude = p.latitude;
        node.position.longitude = p.longitude;
        std::snprintf(node.user.short_name, sizeof(node.user.short_name), "%04X", unsigned(id & 0xffff));
    }

    void setFix(uint32_t id, const demo::Fix &fix)
    {
        auto &node = nodes[id];
        node.id = id;
        node.position.latitude = fix.latitude_i;
        node.position.longitude = fix.longitude_i;
        std::snprintf(node.user.short_name, sizeof(node.user.short_name), "%04X", unsigned(id & 0xffff));
        node.motion.observe(fix, now, id == 1);
    }

    bool open()
    {
        maps.reset(new (std::nothrow) carto::MapSet(world, media));
        return require(maps && maps->open(camera), "map open failed");
    }

    bool sameRoads()
    {
        auto collect = [](const carto::Roads &index, auto &out) {
            unsigned count = 0;
            index.forEach([&](const auto &name, const auto &segment) {
                auto &r = out[count++];
                r.id = name.id;
                std::memcpy(r.name, name.text, sizeof(r.name));
                r.x = segment.x;
                r.y = segment.y;
                r.u = segment.u;
                r.v = segment.v;
                r.major = name.major;
            });
            return count;
        };
        const auto count = collect(roads, actualRoads);
        if (count != collect(coldRoads, expectedRoads))
            return require(false, "road count differs from cold map");
        for (unsigned i = 0; i < count; ++i) {
            const auto &a = actualRoads[i], &b = expectedRoads[i];
            if (!require(a.id == b.id && !std::strncmp(a.name, b.name, sizeof(a.name)) && a.x == b.x && a.y == b.y &&
                             a.u == b.u && a.v == b.v && a.major == b.major,
                         "road index differs from cold map"))
                return false;
        }
        if (!(result.step % 8))
            for (int y : {20, 70, 120, 165})
                for (int x : {32, 96, 160, 224, 288})
                    for (int course : {0, 90}) {
                        const auto *a = roads.nearest({x, y}, course, camera.metersPerPixel());
                        const auto *b = coldRoads.nearest({x, y}, course, camera.metersPerPixel());
                        if (!require((!a && !b) || (a && b && !std::strcmp(a, b)), "nearest road differs from cold map"))
                            return false;
                    }
        return true;
    }

    bool redraw(bool force = false, bool worldOnly = false)
    {
        raster.begin(first);
        raster.overlay = nullptr;
        if (camera.takeChange() || force || first) {
            if (!require(maps->render(map, camera, &roads), "map render failed"))
                return false;
            carto::legend(map, camera);
            std::unique_ptr<carto::MapSet> cold(
                new (std::nothrow) carto::MapSet(world, worldOnly ? static_cast<carto::Source &>(empty) : detail));
            if (!require(cold && cold->open(camera) && cold->render(expectedMap, camera, &coldRoads), "cold map render failed"))
                return false;
            carto::legend(expectedMap, camera);
            if (!require(cold->detailed() == maps->detailed(), "wrong map selected") ||
                !require(!std::memcmp(&map, &expectedMap, sizeof(map)), "warm map differs from cold map") || !sameRoads())
                return false;
            raster.compareMap(shadow);
        }
        const auto allowed = [&](const NodeRecord &node) { return !filter || node.id % 5; };
        const auto *point = waypoint ? &destination : nullptr;
        fleet.update(raster, camera, nodes, 1, focus, now, atlas, allowed, point, camera.panned(), guide);
        freshFleet = Fleet{};
        reference.begin(true);
        reference.overlay = nullptr;
        freshFleet.update(reference, camera, nodes, 1, focus, now, atlas, allowed, point, camera.panned(), guide);
        raster.strips([&](unsigned x, unsigned y, unsigned width, unsigned height) {
            if (!require(x + width <= 320 && y + height <= 240 && width && height && height <= 8 && !(width % 8),
                         "invalid LCD update"))
                return;
            for (unsigned row = y; row < y + height; ++row)
                if (row >= 36 && row < 217)
                    raster.expand(row, lcd[row - 36] + x, x, width);
        });
        uint16_t expected[geo::width];
        for (unsigned y = 0; y < geo::height; ++y) {
            reference.expand(y + 36, expected);
            for (unsigned x = 0; x < geo::width; ++x) {
                if (lcd[y][x] == expected[x])
                    continue;
                result.x = x;
                result.y = y;
                result.actual = lcd[y][x];
                result.expected = expected[x];
                return require(false, "incremental LCD differs from fresh redraw");
            }
        }
        if (result.error)
            return false;
        first = false;
        ++result.frames;
        maps->detailed() ? ++result.detailed : ++result.world;
        return true;
    }

    bool basics()
    {
        // The small Podgorica fixture does not include the Virpazar route.
        const auto start = route.origin();
        maps->focus(camera, &start);
        if (camera.zoom() != route.zoom()) {
            maps->focus(camera, nullptr);
            camera.setZoom(route.zoom());
            route = camera;
        }
        camera.pan(1, 0);
        if (!redraw() || !require(lcd[90][160] == rgb565(255, 128, 0), "crosshair missing"))
            return false;
        camera.follow();
        camera.fix(route.origin());
        if (!redraw() || !require(lcd[90][160] == map.pixel(160, 90), "crosshair remained"))
            return false;
        camera.setZoom(7);
        if (!redraw() || !require(!maps->detailed(), "small scale did not select world map"))
            return false;
        camera.setZoom(14);
        if (!redraw() || !require(maps->detailed(), "large scale did not select detail map"))
            return false;

        camera.focus(route.origin());
        place(1, 160, 90);
        for (unsigned id = 2; id <= 39; ++id)
            place(id, 50 + int(id % 9) * 9, 50 + int(id / 9) * 12);
        place(40, 240, 90);
        focus = 40;
        waypoint = true;
        destination = at(40, 40);
        if (!redraw())
            return false;
        unsigned count = 0;
        bool selected = false;
        const auto firstPeer = fleet.nextPeer(0);
        auto peer = firstPeer;
        while (peer && count < 33) {
            selected |= peer == focus;
            ++count;
            peer = fleet.nextPeer(peer);
            if (peer == firstPeer)
                break;
        }
        if (!require(count == 30 && selected, "dense map lost priority or waypoint slot") ||
            !require(lcd[90][160] == 0 && lcd[40][40] == rgb565(200, 8, 118), "priority markers missing"))
            return false;
        const auto pos = nodes[40].position;
        setFix(40, {pos.latitude, pos.longitude, 0, 30});
        if (!redraw())
            return false;
        const auto moving = lcd[82][240];
        now += Motion::peerLifetime;
        if (!redraw() || !require(!nodes[40].motion.moving(now, false), "peer motion did not expire") ||
            !require(lcd[82][240] != moving, "expired peer left a moving marker"))
            return false;
        return true;
    }

    bool storage()
    {
        camera.focus(route.origin());
        camera.setZoom(14);
        camera.follow();
        for (int allowance = 0; allowance < 8; ++allowance) {
            media.remaining = -1;
            if (!open())
                return false;
            const auto failures = media.failures;
            media.remaining = allowance;
            if (!redraw(true, true) || !require(media.failures > failures && !maps->detailed(), "SD failure not exercised") ||
                !require(camera.following(), "SD failure cancelled GPS follow"))
                return false;
        }
        media.remaining = -1;
        if (!open() || !redraw(true) || !require(maps->detailed(), "SD map did not recover"))
            return false;
        result.mediaFailures = media.failures;
        return true;
    }

    bool edges()
    {
        nodes.clear();
        focus = 0;
        waypoint = guide = filter = false;
        camera.focus(route.origin());
        struct Edge {
            int x, y, sampleX, sampleY;
            bool atlas, visible;
        };
        static constexpr Edge cases[] = {{0, 90, 0, 90, false, true},       {-1, 90, 0, 90, false, false},
                                         {319, 90, 319, 90, false, true},   {320, 90, 319, 90, false, false},
                                         {160, 0, 160, 0, false, true},     {160, -1, 160, 0, false, false},
                                         {160, 180, 160, 180, false, true}, {160, 181, 160, 180, false, false},
                                         {160, 159, 160, 159, true, true},  {160, 160, 160, 159, true, false}};
        for (const auto &edge : cases) {
            atlas = edge.atlas;
            place(2, edge.x, edge.y);
            if (!redraw())
                return false;
            const auto expected = edge.visible ? MapPixels::palette[MapPixels::Pin] : map.pixel(edge.sampleX, edge.sampleY);
            if (!require(lcd[edge.sampleY][edge.sampleX] == expected, "marker clipping or edge clearing failed"))
                return false;
        }
        nodes.clear();
        atlas = false;
        return true;
    }

    bool dynamic(unsigned steps)
    {
        static constexpr int edgesX[] = {-1, 0, 1, 10, 159, 309, 318, 319, 320};
        static constexpr int edgesY[] = {-1, 0, 1, 10, 90, 149, 159, 160, 179, 180, 181};
        for (result.step = 0; result.step < steps; ++result.step) {
            now += result.step % 53 ? 1250 : Motion::peerLifetime + 1;
            for (unsigned id = 1; id <= 3; ++id)
                if (id == 1 || pick(4))
                    setFix(id, demo::routes[id - 1].fix(route, result.step * 0.8, 2));
            const auto &own = nodes[1].position;
            switch (pick(30)) {
            case 0:
                camera.pan(-32, 0);
                break;
            case 1:
                camera.pan(32, 0);
                break;
            case 2:
                camera.pan(0, 32);
                break;
            case 3:
                camera.pan(0, -32);
                break;
            case 4:
                camera.setZoom(7);
                break;
            case 5:
                camera.setZoom(14);
                break;
            case 6:
                camera.setZoom(15);
                break;
            case 7:
                camera.setZoom(17);
                break;
            case 8:
                camera.follow();
                break;
            case 9:
                camera.focus(route.origin());
                break;
            case 10:
                camera.setZoom(8);
                break;
            case 11:
                camera.focus(geo::project(424500000, 184500000));
                break;
            case 12:
                camera.focus(geo::project(424500000, 179000000));
                break;
            }
            camera.fix(geo::project(own.latitude, own.longitude));
            const uint32_t id = 4 + pick(45);
            if (!pick(4))
                nodes.erase(id);
            else
                place(id, edgesX[pick(std::size(edgesX))], edgesY[pick(std::size(edgesY))]);
            if (!(result.step % 9))
                place(4 + pick(45), 25 + int(pick(270)), 20 + int(pick(140)));
            if (!(result.step % 7)) {
                waypoint = pick(2);
                guide = pick(2);
                destination = at(int(pick(801)) - 240, int(pick(601)) - 210);
                atlas = pick(2);
                filter = pick(2);
                focus = pick(2) ? 4 + pick(45) : 0;
            }
            if (!redraw())
                return false;
        }
        return true;
    }

  public:
    Scenario(carto::Source &base, carto::Source &card, unsigned seed) : world(base), detail(card), media(card), random(seed)
    {
        result.seed = seed;
        raster.map = &map;
        reference.map = &expectedMap;
        route.focus(geo::project(422462724, 190906057));
        route.setZoom(14);
        camera = route;
    }

    Result run(unsigned steps)
    {
        if (require(world.size() && detail.size(), "both world and detail maps are required") && open() && basics() && edges() &&
            storage() && dynamic(steps))
            result.passed = true;
        return result;
    }
};

inline Result run(carto::Source &world, carto::Source &detail, unsigned seed, unsigned steps)
{
#ifdef ARCH_ESP32
    void *memory = heap_caps_malloc(sizeof(Scenario), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void *memory = std::malloc(sizeof(Scenario));
#endif
    if (!memory)
        return {false, "scenario allocation failed", seed};
    auto *scenario = new (memory) Scenario(world, detail, seed);
    const auto result = scenario->run(steps);
    scenario->~Scenario();
    std::free(memory);
    return result;
}
} // namespace map_dynamic
