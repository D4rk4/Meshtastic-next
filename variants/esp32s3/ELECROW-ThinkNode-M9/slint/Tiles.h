#pragma once
#include "../FlipCtlModel.h"
#include "GeoView.h"
#include "Raster.h"
#include <memory>

namespace flipctl
{
namespace carto { class Roads; }
class TileMap
{
    struct Archive;
    std::unique_ptr<Archive> archive;
    std::string style;
    bool vectorMap = false;
    bool mapSelected = false;
    bool dirty = true;

  public:
    TileMap();
    ~TileMap();
    void release();
    geo::View view;
    const char *title() const { return vectorMap ? "> Garmin / OSM" : "> Map / Tiles"; }
    bool focus(const NodeStore::Records &nodes, uint32_t id);
    void nextStyle();
    bool draw(MapPixels &pixels, bool reset, carto::Roads *roads);
};
} // namespace flipctl
