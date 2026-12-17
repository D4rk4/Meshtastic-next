#pragma once
#include "../FlipCtlPaint.h"
#include "Frame.h"
#include "Translations.h"
#include <algorithm>
#include <string_view>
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

    struct Storage {
        std::vector<Block> blocks;
        std::vector<std::string> labels;
    };
    Storage &storage;
    size_t labelCount = 0;
    Language language;

    ListFrame(slint::Frame &f, std::array<Icon, 6> &symbols, Storage &reusable, Language selected = Language::English)
        : frame(f), icons(symbols), storage(reusable), language(selected)
    {
        frame.mode = slint::List;
        frame.language = unsigned(language);
        frame.selected = -1;
    }

    ~ListFrame()
    {
        storage.blocks.clear();
        for (size_t i = 0; i < labelCount; ++i)
            storage.labels[i].clear();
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
        frame.buttons[0] = trStatic(language, a);
        frame.buttons[1] = trStatic(language, b);
        frame.buttons[2] = trStatic(language, c);
        frame.buttons[3] = trStatic(language, d);
    }

    void box(int x, int y, int w, int h, uint32_t color = INK, int radius = 0, int border = 0)
    {
        storage.blocks.push_back({x, y, w, h, color, radius, border, 0, 0, 0, nullptr});
    }

    void text(int x, int y, int w, std::string_view label, int size = 14, uint32_t color = INK, Align align = Align::Start,
              int wrap = 0)
    {
        const int alignment = align == Align::End ? 2 : align == Align::Center ? 1 : 0;
        const bool nonAscii =
            std::any_of(label.begin(), label.end(), [](char c) { return static_cast<unsigned char>(c) >= 128; });
        const bool missingYo = label.find("Ё") != label.npos || label.find("ё") != label.npos;
        const int face = (size == 20 && nonAscii) || (size == 12 && missingYo) ? 14 : size;
        storage.blocks.push_back({x, y, w, wrap ? wrap : (size == 20 ? 25 : 17), color, 0, 0, alignment, face, wrap, nullptr});
        if (labelCount == storage.labels.size())
            storage.labels.emplace_back();
        storage.labels[labelCount++].assign(label);
    }

    void right(int end, int y, int w, std::string_view label, int size = 12, uint32_t color = INK)
    {
        text(end - w, y, w, label, size, color, Align::End);
    }

    void icon(Icon image, int, int y)
    {
        // The composer has a single leading icon and no menu rows.
        icons[0] = image;
        frame.rowTop = y;
        frame.rowHeight = image.front().height;
    }

    // Bind borrowed pointers after the vectors stop growing.
    void finish()
    {
        unsigned next = 0;
        for (auto &block : storage.blocks)
            if (block.font)
                block.label = storage.labels[next++].c_str();
        frame.blockCount = storage.blocks.size();
        frame.blocks = storage.blocks.data();
    }
};
} // namespace flipctl::slint
