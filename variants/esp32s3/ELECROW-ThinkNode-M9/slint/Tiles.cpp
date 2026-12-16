#ifdef M9_SLINT
#include "Tiles.h"
#include "Atlas.h"
#include "Garmin.h"
#include "TileArchive.h"
#include <memory>
#include <esp_heap_caps.h>
#include "SPILock.h"
#include <SD.h>
#include <lgfx/utility/lgfx_pngle.h>
#include <lgfx/utility/lgfx_miniz.h>

namespace flipctl
{
namespace
{
constexpr auto imgPath = "/Garmin/gmapsupp.img";
struct CardFile : carto::Source {
    File file;
    uint32_t length;
    CardFile()
    {
        concurrency::LockGuard guard(spiLock);
        file = SD.open(imgPath);
        length = file ? file.size() : 0;
    }
    ~CardFile()
    {
        concurrency::LockGuard guard(spiLock);
        file.close();
    }
    uint32_t size() const override { return length; }
    bool read(uint32_t pos, uint8_t *dst, size_t count) override
    {
        concurrency::LockGuard guard(spiLock);
        return file.seek(pos) && file.read(dst, count) == count;
    }
};
}

// Bind cached pages to the open file, never to its path. Release the
// handle and PSRAM together on map exit, style change, sleep or I/O error.
struct TileMap::Archive {
    CardFile file;
    carto::PageCache pages{file};
};

TileMap::TileMap() = default;
TileMap::~TileMap() = default;

void TileMap::release()
{
    archive.reset();
    dirty = true;
}

bool TileMap::focus(const NodeStore::Records &nodes, uint32_t id)
{
    if (!mapSelected)
        nextStyle();
    auto it = nodes.find(id);
    if (it != nodes.end() && geo::Atlas::located(it->second)) {
        view.focus(geo::project(it->second.position.latitude, it->second.position.longitude));
    } else if (vectorMap) {
        CardFile source;
        std::unique_ptr<carto::Garmin> img(new (std::nothrow) carto::Garmin(source, view));
        if (!img || !img->center(view))
            return false;
    } else {
        return false;
    }
    dirty = true;
    return true;
}

#include "TileReader.inc"
}
#endif
