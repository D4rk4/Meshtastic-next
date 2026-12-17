#ifdef M9_SLINT
#include "VectorMap.h"
#include "Atlas.h"
#include "MapSet.h"
#include "SPILock.h"
#include <LittleFS.h>
#include <SD.h>
#include <memory>

namespace flipctl
{
namespace
{
struct MapFile : carto::Source {
    File file;
    uint32_t length;
    MapFile(fs::FS &store, const char *path)
    {
        concurrency::LockGuard guard(spiLock);
        file = store.open(path);
        length = file ? file.size() : 0;
    }
    ~MapFile()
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
} // namespace

// Bind cached pages to the open file, never to its path. Release the
// handle and PSRAM together on map exit, sleep or I/O error.
struct VectorMap::Archive {
    MapFile world{LittleFS, "/Garmin/gmapbmap.img"};
    MapFile detail{SD, "/Garmin/gmapsupp.img"};
    carto::MapSet maps{world, detail};
};

VectorMap::VectorMap() = default;
VectorMap::~VectorMap() = default;

void VectorMap::release()
{
    archive.reset();
    dirty = true;
}

const char *VectorMap::title() const
{
    return archive ? archive->maps.title() : "> Map";
}

bool VectorMap::open()
{
    if (archive)
        return true;
    archive.reset(new (std::nothrow) Archive);
    if (!archive || !archive->maps.open(view)) {
        release();
        return false;
    }
    return true;
}

bool VectorMap::focus(const NodeStore::Records &nodes, uint32_t id)
{
    if (!open())
        return false;
    const auto it = nodes.find(id);
    if (it != nodes.end() && geo::Atlas::located(it->second)) {
        const auto point = geo::project(it->second.position.latitude, it->second.position.longitude);
        archive->maps.focus(view, &point);
    } else {
        archive->maps.focus(view, nullptr);
    }
    dirty = true;
    return true;
}

bool VectorMap::draw(MapPixels &image, bool reset, carto::Roads *roads)
{
    if (!dirty && !reset)
        return false;
    if (!open() || !archive->maps.render(image, view, roads)) {
        archive.reset();
        if (roads)
            roads->clear();
        memset(image.packed, 0x22, sizeof(image.packed));
        carto::label(image, 54, 80, "IMG unavailable or unsupported", MapPixels::Ink, MapPixels::Paper);
    }
    if (archive) {
        cacheHits = archive->maps.hits();
        cacheRequests = archive->maps.requests();
        ++redraws;
    }
    dirty = false;
    carto::legend(image, view);
    return true;
}
} // namespace flipctl
#endif
