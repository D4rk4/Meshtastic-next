#pragma once
#include "../FlipCtlModel.h"
#include "GeoView.h"
#include "Raster.h"

namespace flipctl
{
namespace carto { class Roads; }
class TileMap
{
    std::string style;
    bool vectorMap = false;
    bool mapSelected = false;
    bool dirty = true;

  public:
    geo::View view;
    const char *title() const { return vectorMap ? "> Garmin / OSM" : "> Map / Tiles"; }
    bool focus(const NodeStore::Records &nodes, uint32_t id);
    void pan(int dx, int dy) { view.pan(dx, dy); dirty = true; }
    void zoom(int step) { view.setZoom(view.zoom() + step); dirty = true; }
    void nextStyle();
    bool draw(MapPixels &pixels, bool reset, carto::Roads *roads);
};
} // namespace flipctl
