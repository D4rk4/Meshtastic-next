#pragma once
#include "../FlipCtlModel.h"
#include "GeoView.h"
#include "Raster.h"

namespace flipctl
{
class TileMap
{
    std::string style;
    bool vectorMap = false;
    bool mapSelected = false;
    uint32_t positions = 0;
    bool dirty = true;

  public:
    geo::View view;
    const char *title() const { return vectorMap ? "> Garmin / OSM" : "> Map / Tiles"; }
    bool focus(const NodeStore::Records &nodes, uint32_t id);
    void pan(int dx, int dy) { view.pan(dx, dy); dirty = true; }
    void zoom(int step) { view.setZoom(view.zoom() + step); dirty = true; }
    void nextStyle();
    bool draw(MapPixels &pixels, const NodeStore::Records &nodes, uint32_t own, bool reset);
};
} // namespace flipctl
