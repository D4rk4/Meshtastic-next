#pragma once

#include "FlipCtlIcons.h"
#include "generated/ui_320x240/fonts.h"
#include <algorithm>
#include <cstring>
#include <string>

extern "C" const lv_font_t flipctl_button_font;

namespace flipctl
{
constexpr int BUTTON_FONT = 13;
constexpr uint32_t AMBER = 0xff8200;
constexpr uint32_t INK = 0x0c0803;
constexpr uint32_t SHADE = 0xe57500;
constexpr uint32_t LINE = 0xb55c00;
constexpr uint32_t MUTED = 0x4e2900;
constexpr int WIDTH = 320;
constexpr int HEIGHT = 240;

inline const lv_font_t *font(int size)
{
    switch (size) {
    case BUTTON_FONT:
        return &flipctl_button_font;
    case 20:
        return &ui_font_montserrat_20;
    case 16:
        return &ui_font_montserrat_16;
    case 14:
        return &ui_font_montserrat_14;
    default:
        return &ui_font_montserrat_12;
    }
}

inline int measure(const char *s, int size)
{
    lv_point_t bounds;
    lv_text_get_size(&bounds, s, font(size), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return bounds.x;
}

inline size_t wrappedPrefix(const std::string &text, int width, int height)
{
    size_t start = 0, end = text.size();
    while (start < end) {
        size_t mid = (start + end + 1) / 2;
        while (mid < end && (static_cast<unsigned char>(text[mid]) & 0xc0) == 0x80)
            ++mid;
        lv_point_t bounds;
        lv_text_get_size(&bounds, text.substr(0, mid).c_str(), font(14), 0, 0, width, LV_TEXT_FLAG_NONE);
        if (bounds.y <= height) {
            start = mid;
        } else {
            end = mid - 1;
            while (end > start && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80)
                --end;
        }
    }
    return start;
}

inline std::string fit(std::string s, int width, int size)
{
    std::replace(s.begin(), s.end(), '\n', ' ');
    if (measure(s.c_str(), size) <= width)
        return s;
    const int limit = width - measure("...", size);
    size_t start = 0, end = s.size();
    while (start < end) {
        size_t mid = (start + end + 1) / 2;
        while (mid > start && (static_cast<unsigned char>(s[mid]) & 0xc0) == 0x80)
            --mid;
        if (mid == start)
            break;
        if (measure(s.substr(0, mid).c_str(), size) <= limit)
            start = mid;
        else
            end = mid - 1;
    }
    return s.substr(0, start) + "...";
}

class Paint
{
    lv_layer_t *layer;
    lv_area_t origin;
    IconAnimation &animation;

  public:
    Paint(lv_event_t *event, IconAnimation &motion) : layer(lv_event_get_layer(event)), animation(motion)
    {
        lv_obj_get_coords(lv_event_get_target_obj(event), &origin);
    }

    void box(int x, int y, int w, int h, uint32_t color = INK, int radius = 0, int border = 0)
    {
        if (w <= 0 || h <= 0)
            return;
        const lv_area_t area{origin.x1 + x, origin.y1 + y, origin.x1 + x + w - 1, origin.y1 + y + h - 1};
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = radius;
        d.bg_opa = border ? LV_OPA_TRANSP : LV_OPA_COVER;
        d.bg_color = d.border_color = lv_color_hex(color);
        d.border_opa = LV_OPA_COVER;
        d.border_width = border;
        lv_draw_rect(layer, &d, &area);
    }

    void text(int x, int y, int w, const std::string &s, int size = 14, uint32_t color = INK,
              lv_text_align_t align = LV_TEXT_ALIGN_LEFT, int wrapHeight = 0)
    {
        if (w <= 0 || s.empty())
            return;
        const auto line = wrapHeight ? s : fit(s, w, size);
        const int h = wrapHeight ? wrapHeight : font(size)->line_height;
        const lv_area_t area{origin.x1 + x, origin.y1 + y, origin.x1 + x + w - 1, origin.y1 + y + h - 1};
        lv_draw_label_dsc_t d;
        lv_draw_label_dsc_init(&d);
        d.text = line.c_str();
        d.text_local = 1;
        d.font = font(size);
        d.align = align;
        d.color = lv_color_hex(color);
        lv_draw_label(layer, &d, &area);
    }

    void right(int end, int y, int w, const std::string &s, int size = 12, uint32_t color = INK)
    {
        text(end - w, y, w, s, size, color, LV_TEXT_ALIGN_RIGHT);
    }

    void icon(Icon strip, int x, int y, bool selected = false, uint32_t color = INK)
    {
        if (strip.empty())
            return;
        const bool animate = selected && strip.size() > 1;
        const auto &frame = strip[animate ? animation.frame % strip.size() : 0];
        const int left = origin.x1 + x;
        const int top = origin.y1 + y;
        const lv_area_t area{left, top, left + static_cast<int>(frame.header.w) - 1, top + static_cast<int>(frame.header.h) - 1};
        if (animate) {
            animation.area = area;
            animation.count = strip.size();
        }
        lv_draw_image_dsc_t d;
        lv_draw_image_dsc_init(&d);
        d.src = &frame;
        d.recolor = lv_color_hex(color);
        d.recolor_opa = LV_OPA_COVER;
        lv_draw_image(layer, &d, &area);
    }

#ifdef M9_SLINT
    void image(const lv_image_dsc_t &src, int y)
    {
        const lv_area_t area{origin.x1, origin.y1 + y, origin.x1 + int(src.header.w) - 1, origin.y1 + y + int(src.header.h) - 1};
        lv_draw_image_dsc_t d;
        lv_draw_image_dsc_init(&d);
        d.src = &src;
        lv_draw_image(layer, &d, &area);
    }
#endif

    void title(const std::string &name, const std::string &extra)
    {
        box(0, 16, WIDTH, 20, SHADE);
        text(5, 17, 14, ">", 16);
        const int w = std::min(measure(extra.c_str(), 12), 126);
        text(20, 17, 290 - w, name, 16);
        right(314, 19, w, extra);
    }

    void row(int y, int h, bool selected, Icon symbol, const std::string &name, const std::string &value = {},
             const std::string &sub = {})
    {
        if (selected) {
            box(4, y, 312, h - 1, INK, 5, 1);
            box(8, y + h - 2, 304, 2);
        } else {
            box(9, y + h - 1, 302, 1, LINE);
        }
        icon(symbol, 11 + (14 - static_cast<int>(symbol.front().header.w)) / 2,
             y + (h - static_cast<int>(symbol.front().header.h)) / 2, selected);
        const int w = std::min(measure(value.c_str(), 12), 111);
        const int top = y + (sub.empty() ? (h - 17) / 2 : 1);
        text(33, top, 258 - w, name, sub.empty() ? 16 : 14);
        right(297, top + 2, w, value);
        text(303, y + (h - 17) / 2, 11, ">");
        text(33, top + 16, 262, sub, 12, MUTED);
    }

    void empty(const char *label, const char *hint)
    {
        text(5, 96, 310, label, 16, INK, LV_TEXT_ALIGN_CENTER);
        text(5, 121, 310, hint, 12, MUTED, LV_TEXT_ALIGN_CENTER);
    }

    void footer(const char *a, const char *b, const char *c, const char *d)
    {
        const char *cells[] = {a, b, c, d};
        box(0, 217, WIDTH, 23, AMBER);
        for (int i = 0; i < 4; ++i) {
            box(i * 80 + 1, 219, 79, 25, INK, 4, 1);
            text(i * 80 + 3, 222, 75, cells[i], BUTTON_FONT, INK, LV_TEXT_ALIGN_CENTER);
        }
    }
};
} // namespace flipctl
