#pragma once
#include "../FlipCtlModel.h"
#include "GeoView.h"
#include "Raster.h"
#include <memory>

namespace flipctl
{
namespace carto
{
class Roads;
}
class VectorMap
{
    struct Archive;
    std::unique_ptr<Archive> archive;
    bool dirty = true;
    bool open();

  public:
    VectorMap();
    ~VectorMap();
    void release();
    const char *title() const;
    geo::View view;
    uint32_t cacheHits = 0, cacheRequests = 0, redraws = 0;
    bool focus(const NodeStore::Records &nodes, uint32_t id);
    bool draw(MapPixels &pixels, bool reset, carto::Roads *roads);
};
} // namespace flipctl
