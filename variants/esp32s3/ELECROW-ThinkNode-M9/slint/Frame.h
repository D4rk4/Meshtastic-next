#pragma once

#include <cstdint>

namespace flipctl::slint
{
enum Mode : int32_t { Dashboard, Tiles, Atlas, List, Work, Detail, Chat, Reader };
struct Marker {
    int32_t x, y;
    uint32_t flags;
};

// MeshWork mixes menu rows with information panels, prompts and text blocks.
// A null label denotes a rectangle. All geometry is in LCD pixels.
struct Block {
    int32_t x, y, width, height;
    uint32_t color;
    int32_t radius, border, align, font, wrap;
    const char *label;
};

// Keep in sync with src/lib.rs. Strings are borrowed only until m9_render returns.
struct Frame {
    Mode mode;
    int32_t selected, gridX, gridY;
    const char *heading, *extra, *name, *radio;
    const char *titles[6], *details[6], *buttons[4];
    const char *subtitles[6];
    const char *region, *indicator, *clock, *messages, *battery;
    int32_t batteryLevel;
    uint32_t charging, sentMask;
    int32_t signal[36];
    uint32_t samples;
    uint32_t count;
    Marker markers[32];
    int32_t rowTop, rowHeight;
    uint32_t blockCount;
    const Block *blocks;
    const char *notice;
};
static_assert(sizeof(Marker) == 12 && sizeof(Frame) == (sizeof(void *) == 4 ? 708 : 840));

extern "C" void *m9_create();
using LineWriter = void (*)(void *, unsigned, unsigned, const uint16_t *, unsigned);
extern "C" bool m9_render(void *, const Frame *, void *, LineWriter);
} // namespace flipctl::slint
