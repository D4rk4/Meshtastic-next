#pragma once
#include "../FlipCtlIcons.h"
#include "Frame.h"
#include "Roads.h"
#include <esp_heap_caps.h>
#include <new>

namespace flipctl::slint
{
class Display
{
    void *handle = nullptr;
    Raster *pixels = nullptr;
    Mode previous = Dashboard;
    bool first = true;
    carto::Roads *roads = nullptr;
    MapPixels *shadow = nullptr;

    static void line(void *context, unsigned y, unsigned start, const uint16_t *src, unsigned len)
    {
        auto &out = *static_cast<Raster *>(context);
        if (out.map && y >= 36 && y < 217) {
            for (unsigned i = 0; i < len; ++i) {
                const auto c = src[i];
                out.map->put(start + i, y - 36,
                             c == 0xfc00                ? MapPixels::Land
                             : c == rgb565(227, 116, 0) ? MapPixels::Grid
                             : c == rgb565(147, 70, 0)  ? MapPixels::Street
                                                        : MapPixels::Ink);
            }
        } else {
            unsigned i = 0;
            while (i < len && (start + i) % 8) {
                out.put(start + i, y, (src[i] >> 11) >= 26);
                ++i;
            }
            for (; i + 8 <= len; i += 8) {
                uint8_t packed = 0;
                for (int bit = 0; bit < 8; ++bit)
                    packed |= ((src[i + bit] >> 11) >= 26) << bit;
                out.store((start + i) / 8, y, packed);
            }
            for (; i < len; ++i)
                out.put(start + i, y, (src[i] >> 11) >= 26);
        }
    }

  public:
    bool inverted = false;
    bool available()
    {
        if (handle)
            return true;
        void *mem = heap_caps_malloc(sizeof(Raster), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!mem)
            return false;
        pixels = new (mem) Raster{};
        handle = m9_create();
        if (!handle) {
            heap_caps_free(pixels);
            pixels = nullptr;
        }
        return handle != nullptr;
    }

    bool prepare(Mode mode)
    {
        if (!available())
            return false;
        const bool map = mode == Chart || mode == Atlas;
        if (mode != Chart && shadow) {
            heap_caps_free(shadow);
            shadow = nullptr;
        }
        if (mode != Chart && roads) {
            heap_caps_free(roads);
            roads = nullptr;
        }
        if (!map && pixels->map) {
            heap_caps_free(pixels->map);
            pixels->map = nullptr;
        }
        if (map && !pixels->map) {
            void *mem = heap_caps_malloc(sizeof(MapPixels), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!mem)
                return false;
            pixels->map = new (mem) MapPixels{};
        }
        if (mode == Chart && !roads) {
            void *mem = heap_caps_malloc(sizeof(carto::Roads), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (mem)
                roads = new (mem) carto::Roads{};
        }
        return true;
    }

    carto::Roads *roadIndex() const { return roads; }

    bool render(const Frame &frame)
    {
        if (!prepare(frame.mode))
            return false;
        const bool map = frame.mode == Chart || frame.mode == Atlas;
        pixels->overlay = nullptr;
        pixels->begin(first);
        pixels->setInverted(inverted);
        if (frame.mode == Atlas || (previous != frame.mode && (map || previous == Chart || previous == Atlas)))
            pixels->mapChanged();
        if (!m9_render(handle, &frame, pixels, line))
            return false;
        if (frame.mode == Atlas)
            carto::north(*pixels->map);
        first = false;
        previous = frame.mode;
        return true;
    }

    void chartChanged(bool force)
    {
        if (!shadow) {
            void *mem = heap_caps_malloc(sizeof(MapPixels), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (mem)
                shadow = new (mem) MapPixels{};
            force = true;
        }
        if (force) {
            pixels->mapChanged();
            if (shadow)
                *shadow = *pixels->map;
        } else {
            pixels->compareMap(*shadow);
        }
    }

    bool wasChart() const { return previous == Chart; }
    Raster *data() const { return pixels; }
    void icon(const Mask &mask, int x, int y, bool selected, bool replace = false)
    {
        for (unsigned j = 0; j < mask.height; ++j)
            for (unsigned i = 0; i < mask.width; ++i)
                if (unsigned(x + int(i)) < 320 && unsigned(y + int(j)) < 240 && (replace || mask.data[j * mask.stride + i]))
                    pixels->put(x + i, y + j, mask.data[j * mask.stride + i] ? selected : !selected);
    }
};
} // namespace flipctl::slint
