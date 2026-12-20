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
            out.pack(y, start, src, len);
        }
    }

  public:
    Display() = default;
    Display(const Display &) = delete;
    Display &operator=(const Display &) = delete;

#if defined(M9_SIM_TEST) && !defined(M9_ESP_EMU)
    // Host replays also construct scoped screens. The device display lives for the firmware lifetime.
    ~Display()
    {
        if (handle)
            m9_destroy(handle);
        if (pixels)
            heap_caps_free(pixels->map);
        heap_caps_free(shadow);
        heap_caps_free(roads);
        heap_caps_free(pixels);
    }
#endif

    bool inverted = false;
    bool available()
    {
        if (handle)
            return true;
        void *mem = heap_caps_malloc(sizeof(Raster), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!mem)
            return false;
        pixels = new (mem) Raster{};
        handle = m9_create(
            [](void *context, unsigned from, unsigned to, unsigned height) {
                auto &out = *static_cast<Raster *>(context);
                // The first four bytes belong to the controller's icon, which stays in its slot.
                for (unsigned y = 0; y < height; ++y)
                    for (unsigned x = 4; x < 40; ++x)
                        out.store(x, to + y, out.bits[from + y][x]);
            },
            [](void *context, unsigned y, const uint8_t *line) { static_cast<Raster *>(context)->redLine(y, line); });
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
