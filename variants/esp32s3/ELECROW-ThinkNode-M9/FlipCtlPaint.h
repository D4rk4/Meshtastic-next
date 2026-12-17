#pragma once
#include "FlipCtlIcons.h"
#include "FlipCtlInput.h"
#include <algorithm>
#include <cstring>

namespace flipctl
{
constexpr uint32_t AMBER = 0xff8200;
constexpr uint32_t INK = 0x0c0803;
constexpr uint32_t SHADE = 0xe57500;
constexpr uint32_t MUTED = 0x4e2900;
enum class Align { Start, Center, End };

inline int advance(std::string_view text, size_t i)
{
#include "fonts/advances.inc"
    const auto c = uint8_t(text[i]);
    if (c >= 32 && c <= 126)
        return latin[c - 32];
    if (c >= 0xc2 && c <= 0xd2 && i + 1 < text.size()) {
        const unsigned cp = (c & 31) * 64 + (uint8_t(text[i + 1]) & 63);
        if (cp - 0x400 < std::size(cyrillic))
            return cyrillic[cp - 0x400];
        if (cp - 0xa0 < std::size(extended))
            return extended[cp - 0xa0];
        if (cp - 0x380 < std::size(greek))
            return greek[cp - 0x380];
        if (cp == 0x18f || cp == 0x259)
            return cp == 0x18f ? 7 : 6;
    }
    return 10;
}

inline int measure(std::string_view text)
{
    int width = 0;
    for (size_t i = 0; i < text.size(); i = nextChar(text, i))
        width += advance(text, i);
    return width;
}

// Respect explicit line breaks and split only at UTF-8 boundaries. The same
// limit is used to navigate MeshWork results and to render the selected page.
inline size_t wrappedPrefix(std::string_view text, int width, int height)
{
    int lines = std::max(1, height / 17);
    int used = 0;
    size_t space = 0;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '\n') {
            if (--lines == 0)
                return i + 1;
            used = 0;
            space = 0;
            ++i;
            continue;
        }
        const int w = advance(text, i);
        if (used && used + w > width) {
            if (space)
                i = space;
            if (--lines == 0)
                return i;
            used = 0;
            space = 0;
            continue;
        }
        used += w;
        if (text[i] == ' ')
            space = i + 1;
        i = nextChar(text, i);
    }
    return text.size();
}
} // namespace flipctl
