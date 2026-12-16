#ifdef M9_SLINT
#include "VectorMap.h"
#include "Atlas.h"
#include "Garmin.h"
#include <memory>
#include "SPILock.h"
#include <SD.h>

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
// handle and PSRAM together on map exit, sleep or I/O error.
struct VectorMap::Archive {
    CardFile file;
    carto::PageCache pages{file};
};

VectorMap::VectorMap() = default;
VectorMap::~VectorMap() = default;

void VectorMap::release()
{
    archive.reset();
    dirty = true;
}

bool VectorMap::focus(const NodeStore::Records &nodes, uint32_t id)
{
    if (!archive)
        archive.reset(new (std::nothrow) Archive);
    if (!archive || !archive->file.size()) {
        release();
        return false;
    }
    const auto it = nodes.find(id);
    if (it != nodes.end() && geo::Atlas::located(it->second)) {
        view.focus(geo::project(it->second.position.latitude, it->second.position.longitude));
    } else {
        std::unique_ptr<carto::Garmin> img(new (std::nothrow) carto::Garmin(archive->pages, view));
        if (!img || !img->center(view)) {
            release();
            return false;
        }
    }
    dirty = true;
    return true;
}

bool VectorMap::draw(MapPixels &image, bool reset, carto::Roads *roads)
{
    if (!dirty && !reset)
        return false;
    if (!archive)
        archive.reset(new (std::nothrow) Archive);
    if (!archive || !archive->file.size() || !carto::renderCached(archive->pages, image, view, roads)) {
        archive.reset();
        if (roads)
            roads->clear();
        memset(image.packed, 0x22, sizeof(image.packed));
        carto::label(image, 54, 80, "IMG unavailable or unsupported", MapPixels::Ink, MapPixels::Paper);
    }
    dirty = false;
    carto::legend(image, view);
    return true;
}
} // namespace flipctl
#endif
