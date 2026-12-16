#pragma once
#include "../FlipCtlModel.h"
#include "GeoView.h"
#include "Raster.h"
#include <memory>

namespace flipctl
{
namespace carto { class Roads; }
class VectorMap
{
    struct Archive;
    std::unique_ptr<Archive> archive;
    bool dirty = true;

  public:
    VectorMap();
    ~VectorMap();
    void release();
    geo::View view;
    bool focus(const NodeStore::Records &nodes, uint32_t id);
    bool draw(MapPixels &pixels, bool reset, carto::Roads *roads);
};
} // namespace flipctl
