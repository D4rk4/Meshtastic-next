namespace
{
using Bytes = std::vector<uint8_t, NodeStoreAllocator<uint8_t>>;

bool readBlock(File &file, tiles::Span range, Bytes &data)
{
    if (!range.length || range.length > 512 * 1024 || range.offset > UINT32_MAX ||
        !tiles::Span{0, file.size()}.contains(range))
        return false;
    data.resize(range.length);
    return file.seek(range.offset) && file.read(data.data(), data.size()) == data.size();
}

bool unpackDirectory(Bytes &data)
{
    if (data.size() < 18 || data[0] != 31 || data[1] != 139 || data[2] != 8 || data[3] & 0xe0)
        return false;
    const auto flags = data[3];
    size_t start = 10, end = data.size() - 8;
    if (flags & 4) {
        if (end < 12)
            return false;
        start += 2 + tiles::little(data.data() + 10, 2);
    }
    for (unsigned flag : {8, 16})
        if (flags & flag)
            while (start < end && data[start++]) {}
    if (flags & 2)
        start += 2;
    size_t size = tiles::little(data.data() + end + 4, 4);
    if (!size || size > 512 * 1024 || start >= end)
        return false;
    Bytes decoded(size);
    std::vector<lgfx_tinfl_decompressor, NodeStoreAllocator<lgfx_tinfl_decompressor>> stream(1);
    lgfx_tinfl_init(stream.data());
    size_t length = end - start;
    if (lgfx_tinfl_decompress(stream.data(), data.data() + start, &length, decoded.data(), decoded.data(), &size,
                              TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) != TINFL_STATUS_DONE || size != decoded.size())
        return false;
    data.swap(decoded);
    return true;
}

bool archiveTile(File &file, uint64_t id, Bytes &data)
{
    if (!readBlock(file, {0, 127}, data) || memcmp(data.data(), "PMTiles\x03", 8) ||
        data[99] != 1 || data[98] != 1 || (data[97] != 1 && data[97] != 2))
        return false;
    const bool gzip = data[97] == 2;
    auto section = [&](size_t i) { return tiles::Span{tiles::little(&data[i], 8), tiles::little(&data[i + 8], 8)}; };
    auto directory = section(8);
    const auto leaves = section(40), images = section(56);
    const tiles::Span whole{0, file.size()};
    if (!whole.contains(leaves) || !whole.contains(images))
        return false;
    for (unsigned level = 0; level < 4; ++level) {
        if (!readBlock(file, directory, data) || (gzip && !unpackDirectory(data)))
            return false;
        tiles::Span entry{};
        bool leaf = false;
        if (!tiles::locate(data.data(), data.size(), id, entry, leaf))
            return false;
        const auto parent = leaf ? leaves : images;
        if (!parent.contains(entry))
            return false;
        entry.offset += parent.offset;
        if (!leaf)
            return readBlock(file, entry, data);
        directory = entry;
    }
    return false;
}

struct Tile {
    const Bytes &data;
    MapPixels &pixels;
    int x, y;
    size_t offset = 0;

    static uint32_t read(void *ctx, uint8_t *dst, uint32_t len)
    {
        auto &t = *static_cast<Tile *>(ctx);
        const size_t n = std::min<size_t>(len, t.data.size() - t.offset);
        if (dst)
            memcpy(dst, t.data.data() + t.offset, n);
        t.offset += n;
        return n;
    }

    static void draw(void *ctx, uint32_t x, uint32_t y, uint_fast8_t step, size_t count, const uint8_t *p)
    {
        auto &t = *static_cast<Tile *>(ctx);
        const int row = t.y + int(y);
        if (row < 0 || row >= 181)
            return;
        for (size_t i = 0; i < count; ++i, p += 4) {
            const int col = t.x + int(x + i * step);
            if (col >= 0 && col < 320 && p[0])
                t.pixels.put(col, row, MapPixels::tileColor(p[1], p[2], p[3]));
        }
    }

    void decode()
    {
        auto *png = lgfx_pngle_new();
        if (!png)
            return;
        if (lgfx_pngle_prepare(png, read, this) >= 0 && lgfx_pngle_get_width(png) == 256 && lgfx_pngle_get_height(png) == 256)
            lgfx_pngle_decomp(png, draw);
        lgfx_pngle_destroy(png);
    }
};
} // namespace

void TileMap::nextStyle()
{
    concurrency::LockGuard guard(spiLock);
    std::string first, next;
    File folder = SD.open("/map");
    if (folder && folder.isDirectory()) {
        while (File item = folder.openNextFile()) {
            const std::string name = item.name();
            if (!item.isDirectory() || name.empty() || name.front() == '.' || name.find_first_not_of("0123456789") == name.npos)
                continue;
            if (first.empty() || name < first)
                first = name;
            if (name > style && (next.empty() || name < next))
                next = name;
        }
    }
    const bool img = SD.exists(imgPath);
    vectorMap = img && (!mapSelected || (!vectorMap && next.empty()));
    mapSelected = true;
    style = vectorMap ? "" : next.empty() ? first : next;
    dirty = true;
}

bool TileMap::draw(MapPixels &image, const NodeStore::Records &nodes, uint32_t own, bool reset)
{
    // GPS updates smaller than one pixel do not require another SD read.
    uint32_t key = own;
    for (const auto &[id, node] : nodes) {
        if (!geo::Atlas::located(node))
            continue;
        const auto pos = view.pixel(geo::project(node.position.latitude, node.position.longitude));
        if (unsigned(pos.x + 8) < 336 && unsigned(pos.y + 16) < 210)
            key = ((key ^ id) * 16777619u) ^ uint32_t(pos.x + (pos.y + 16) * 512);
    }
    if (!dirty && !reset && key == positions)
        return false;
    positions = key;
    memset(image.packed, 0x22, sizeof(image.packed));
    if (vectorMap) {
        CardFile file;
        if (!carto::renderImg(file, image, view))
            carto::label(image, 54, 80, "IMG unavailable or unsupported", MapPixels::Ink, MapPixels::Paper);
    } else {
        const int n = 1 << view.zoom();
        const int top = view.top(), left = view.left();
        const std::string base = style.empty() ? "/map" : "/map/" + style;
        const std::string archive = base + "/" + (style.empty() ? "map" : style) + ".pmtiles";
        Bytes data;
        for (int y = top / 256; y < n && y * 256 < top + 181; ++y) {
            for (int x = (left < 0 ? -1 : left / 256); x * 256 < left + 320; ++x) {
                const int wrapped = (x + n) % n;
                const auto path = base + "/" + std::to_string(view.zoom()) + "/" + std::to_string(wrapped) + "/" +
                                  std::to_string(y) + ".png";
                {
                    concurrency::LockGuard guard(spiLock);
                    File file = SD.open(path.c_str());
                    if (file) {
                        if (!readBlock(file, {0, file.size()}, data))
                            continue;
                    } else {
                        file = SD.open(archive.c_str());
                        if (!file || !archiveTile(file, tiles::tileId(view.zoom(), wrapped, y), data))
                            continue;
                    }
                }
                Tile{data, image, x * 256 - left, y * 256 - top}.decode();
            }
        }
    }
    dirty = false;
    for (const auto &[id, node] : nodes) {
        if (geo::Atlas::located(node)) {
            const auto p = view.pixel(geo::project(node.position.latitude, node.position.longitude));
            image.mark(p.x, p.y, id == own, false);
        }
    }
    carto::legend(image, view);
    return true;
}
