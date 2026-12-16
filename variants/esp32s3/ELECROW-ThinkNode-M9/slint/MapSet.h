#pragma once
#include "Garmin.h"

namespace flipctl::carto
{
// One page cache per open map screen. The camera belongs to the caller, so
// crossing a boundary never moves the viewport or cancels GPS tracking.
class MapSet
{
    Source &world, &detail;
    PageCache pages;
    ImgIndex worldIndex, detailIndex;
    Garmin::Bounds coverage{};
    bool available = false, hasWorld = false, usingDetail = false;

    bool drawWorld(C &pixels, const geo::View &view, Roads *roads)
    {
        if (!hasWorld)
            return false;
        pages.bind(world);
        hasWorld = renderCached(pages, pixels, view, roads, Background::Ocean, &worldIndex);
        return hasWorld;
    }

  public:
    MapSet(Source &base, Source &card) : world(base), detail(card), pages(card) {}

    bool open(const geo::View &view)
    {
        if (detail.size()) {
            std::unique_ptr<Garmin> img(new (std::nothrow) Garmin(pages, view, &detailIndex));
            available = img && img->bounds(coverage);
        }
        hasWorld = world.size() != 0;
        return available || hasWorld;
    }

    bool detailed() const { return usingDetail; }
    const char *title() const { return usingDetail ? "> Garmin / microSD" : "> World / M9"; }

    void focus(geo::View &view, const geo::Point *position) const
    {
        if (position) {
            view.focus(*position);
            if (!available || !coverage.contains(*position))
                view.setZoom(std::min(view.zoom(), 7));
        } else if (available) {
            view.focus(coverage.midpoint());
        } else {
            view.focus({0.5, 0.5});
            view.setZoom(1);
        }
    }

    bool render(C &pixels, const geo::View &view, Roads *roads)
    {
        usingDetail = false;
        using GarminCoverage = Garmin::Bounds::Coverage;
        const auto area = available && scaleMeters(view) <= 20000 ? coverage.coverage(view) : GarminCoverage::None;
        if (area == GarminCoverage::None && drawWorld(pixels, view, roads))
            return true;
        if (!available)
            return false;

        // Only read a second file when an edge of the regional map is visible.
        const bool overlay = area == GarminCoverage::Partial && drawWorld(pixels, view, roads);
        pages.bind(detail);
        if (renderCached(pages, pixels, view, roads, overlay ? Background::Overlay : Background::Land, &detailIndex)) {
            usingDetail = true;
            return true;
        }
        available = false;
        return drawWorld(pixels, view, roads);
    }
};
} // namespace flipctl::carto
