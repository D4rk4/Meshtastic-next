#pragma once
#include "GeoView.h"
#include "Raster.h"
#include <cstdlib>
#ifdef ARCH_ESP32
#include <esp_heap_caps.h>
#endif

namespace flipctl::carto
{
// Only static polygon fills are reusable. All labels, roads and markers
// are resolved again against the new viewport.
class TerrainCache
{
    MapPixels *saved = nullptr;
    geo::Point center{};
    int zoom = 0;
    bool world = false;

  public:
    struct Clip {
        int left = 0, top = 0, right = geo::width, bottom = geo::height;
    };
    unsigned reused = 0;
    TerrainCache() = default;
    TerrainCache(const TerrainCache &) = delete;
    TerrainCache &operator=(const TerrainCache &) = delete;
    ~TerrainCache() { reset(); }

    void reset()
    {
        if (!saved)
            return;
        std::free(saved);
        saved = nullptr;
        zoom = 0;
    }

    Clip restore(MapPixels &out, const geo::View &view, bool base)
    {
        if (!saved || zoom != view.zoom() || world != base)
            return {};
        const double scale = 256U << zoom;
        const double dx = (view.origin().x - center.x) * scale;
        const double dy = (view.origin().y - center.y) * scale;
        if (dx != int(dx) || dy != int(dy) || std::abs(dx) >= geo::width || std::abs(dy) >= geo::height)
            return {};
        Clip clip;
        if (!dy && dx && !(int(dx) & 1)) {
            // Half-pixel ties can round in opposite directions across the center.
            const double step = std::min(1.0, scale / 16777216.0);
            if (std::remainder((center.x - 0.5) * scale - 0.5, step) == 0)
                return {};
            const int start = std::max(0, -int(dx)), end = std::min(geo::width, geo::width - int(dx));
            for (int y = 0; y < geo::height; ++y)
                std::memcpy(out.packed[y] + start / 2, saved->packed[y] + (start + int(dx)) / 2, (end - start) / 2);
            if (dx > 0)
                clip.left = end;
            else
                clip.right = start;
        } else if (world && zoom < 9 && !dx && dy) {
            // At street zoom the local projection changes scale with latitude.
            const int start = std::max(0, -int(dy)), end = std::min(geo::height, geo::height - int(dy));
            std::memcpy(out.packed + start, saved->packed + (start + int(dy)), (end - start) * sizeof(out.packed[0]));
            if (dy > 0)
                clip.top = end;
            else
                clip.bottom = start;
        } else {
            return {};
        }
        ++reused;
        return clip;
    }

    void remember(const MapPixels &out, const geo::View &view, bool base)
    {
        if (!saved) {
#ifdef ARCH_ESP32
            saved = static_cast<MapPixels *>(heap_caps_malloc(sizeof(MapPixels), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
            saved = static_cast<MapPixels *>(std::malloc(sizeof(MapPixels)));
#endif
        }
        if (!saved)
            return;
        center = view.origin();
        zoom = view.zoom();
        world = base;
        *saved = out;
    }
};
} // namespace flipctl::carto
