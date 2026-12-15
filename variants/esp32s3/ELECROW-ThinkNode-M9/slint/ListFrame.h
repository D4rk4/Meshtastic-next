#pragma once
#include "../FlipCtlPaint.h"
#include "Frame.h"
#include <vector>

namespace flipctl::slint
{
// Collect only the visible rows, using the same model as
// the fallback painter. All borrowed strings survive the synchronous render.
struct ListFrame {
    slint::Frame &frame;
    std::array<Icon, 6> &icons;
    unsigned rows = 0;
    std::string heading, extra;
    struct Row {
        std::string title, detail, subtitle;
    };
    Row data[6];

    ListFrame(slint::Frame &f, std::array<Icon, 6> &symbols) : frame(f), icons(symbols)
    {
        frame.mode = slint::List;
        frame.selected = -1;
    }

    void title(const std::string &name, const std::string &info)
    {
        heading = "> " + name;
        extra = info;
        frame.heading = heading.c_str();
        frame.extra = extra.c_str();
    }

    void empty(const char *label, const char *hint)
    {
        frame.name = label;
        frame.radio = hint;
    }

    void row(int y, int height, bool selected, Icon icon, std::string name, std::string value = {}, std::string sub = {})
    {
        if (rows >= std::size(data))
            return;
        if (!rows) {
            frame.rowTop = y;
            frame.rowHeight = height;
        }
        const auto i = rows++;
        if (selected)
            frame.selected = i;
        icons[i] = icon;
        std::replace(sub.begin(), sub.end(), '\n', ' ');
        data[i] = {std::move(name), std::move(value), std::move(sub)};
        frame.titles[i] = data[i].title.c_str();
        frame.details[i] = data[i].detail.c_str();
        frame.subtitles[i] = data[i].subtitle.c_str();
    }

    void footer(const char *a, const char *b, const char *c, const char *d)
    {
        frame.buttons[0] = a;
        frame.buttons[1] = b;
        frame.buttons[2] = c;
        frame.buttons[3] = d;
    }

    // Text may come from temporaries. Bind the C pointers only once all
    // vectors have stopped growing, including small strings stored inline.
    std::vector<Block> blocks;
    std::vector<std::string> labels;

    void box(int x, int y, int w, int h, uint32_t color = INK, int radius = 0, int border = 0)
    {
        blocks.push_back({x, y, w, h, color, radius, border, 0, 0, 0, nullptr});
    }

    void text(int x, int y, int w, std::string label, int size = 14, uint32_t color = INK,
              lv_text_align_t align = LV_TEXT_ALIGN_LEFT, int wrap = 0)
    {
        const int alignment = align == LV_TEXT_ALIGN_RIGHT ? 2 : align == LV_TEXT_ALIGN_CENTER ? 1 : 0;
        blocks.push_back({x, y, w, wrap ? wrap : font(size)->line_height, color, 0, 0, alignment, size, wrap, nullptr});
        labels.push_back(std::move(label));
    }

    void right(int end, int y, int w, std::string label, int size = 12, uint32_t color = INK)
    {
        text(end - w, y, w, std::move(label), size, color, LV_TEXT_ALIGN_RIGHT);
    }

    void icon(Icon image, int, int y)
    {
        // The composer has a single leading icon and no menu rows.
        icons[0] = image;
        frame.rowTop = y;
        frame.rowHeight = image.front().header.h;
    }

    void finish()
    {
        unsigned next = 0;
        for (auto &block : blocks)
            if (block.font)
                block.label = labels[next++].c_str();
        frame.blockCount = blocks.size();
        frame.blocks = blocks.data();
    }
};
} // namespace flipctl::slint
