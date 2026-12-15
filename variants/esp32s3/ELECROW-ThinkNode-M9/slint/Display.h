#pragma once

#include <algorithm>
#include "Frame.h"
#include <esp_heap_caps.h>
#include "lvgl.h"

namespace flipctl::slint
{
class Display
{
    static constexpr int stride = 320;
    void *handle = nullptr;
    uint16_t *pixels = nullptr;
    lv_image_dsc_t full{}, top{}, bottom{};
    bool attempted = false;

    void band(lv_image_dsc_t &src, int start, int height)
    {
        src.header.magic = LV_IMAGE_HEADER_MAGIC;
        src.header.cf = LV_COLOR_FORMAT_RGB565;
        src.header.w = stride;
        src.header.h = height;
        src.header.stride = stride * sizeof(uint16_t);
        src.data = reinterpret_cast<const uint8_t *>(pixels + start * stride);
        src.data_size = height * src.header.stride;
    }

  public:
    bool available()
    {
        if (!attempted) {
            attempted = true;
            pixels = static_cast<uint16_t *>(heap_caps_malloc(stride * 240 * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (!pixels)
                return false;
            handle = m9_create();
            if (!handle) {
                heap_caps_free(pixels);
                pixels = nullptr;
                return false;
            }
            band(full, 0, 240);
            band(top, 0, 36);
            band(bottom, 217, 23);
        }
        return handle != nullptr;
    }

    bool render(const Frame &frame) { return available() && m9_render(handle, &frame, pixels); }

    template <class Painter> void draw(Painter &p, bool tiles) const
    {
        if (tiles) {
            p.image(top, 0);
            p.image(bottom, 217);
        } else {
            p.image(full, 0);
        }
    }
};
} // namespace flipctl::slint
