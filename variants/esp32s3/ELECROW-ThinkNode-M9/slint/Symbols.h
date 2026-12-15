#pragma once
#include "Cartography.h"

namespace flipctl::carto
{
// Conventional mkgmap point types. Glyphs share the same 16-color chart palette.
// Priority also sets the minimum display zoom via the style and the reader.
struct Symbol {
    uint16_t code;
    uint8_t priority, zoom;
    C::Color color;
    const char *name;
    uint16_t rows[9]; // 9 x 9, MSB on the left
};
inline constexpr Symbol symbols[] = {
    {0x3002, 9, 13, C::Highway, "Medical", {56,56,56,511,511,511,56,56,56}},
    {0x3001, 9, 12, C::Pointer, "Police", {511,511,495,387,455,471,254,124,56}},
    {0x3008, 9, 12, C::Highway, "Fire station", {16,24,88,124,254,239,231,102,36}},
    {0x5000, 8, 13, C::Pin, "Drinking water", {16,16,56,124,254,254,190,92,56}},
    {0x2b01, 6, 14, C::Pointer, "Lodging", {0,256,351,351,287,511,511,257,257}},
    {0x2b02, 4, 16, C::Pointer, "Guest room", {0,256,351,351,287,511,511,257,257}},
    {0x2b03, 6, 12, C::Forest, "Campsite", {40,16,56,56,108,108,198,198,511}},
    {0x2e05, 6, 15, C::Forest, "Pharmacy", {56,56,56,511,511,511,56,56,56}},
    {0x2f01, 6, 13, C::Pointer, "Fuel", {248,138,139,249,253,133,135,128,508}},
    {0x2f08, 6, 14, C::Pointer, "Station", {124,254,130,130,254,186,254,68,68}},
    {0x2f0b, 3, 16, C::Pin, "Parking", {252,198,195,195,254,192,192,192,192}},
    {0x2a00, 3, 16, C::Street, "Food", {338,342,342,470,150,146,146,146,146}},
    {0x2a0e, 3, 16, C::Street, "Cafe", {80,40,0,510,261,261,254,124,0}},
    {0x2e02, 5, 15, C::Street, "Groceries", {384,128,255,127,126,60,0,72,72}},
    {0x2f06, 3, 16, C::Forest, "ATM", {16,124,144,144,124,18,18,124,16}},
    {0x2f0c, 3, 16, C::Pointer, "Toilets", {132,0,462,462,462,142,132,132,132}},
    {0x4c00, 3, 16, C::Pin, "Information", {56,56,0,120,56,56,56,56,124}},
    {0x2c04, 4, 14, C::Forest, "Viewpoint", {68,68,0,140,214,119,51,17,511}},
    {0x6511, 4, 15, C::Lake, "Spring", {0,56,84,146,16,16,0,204,102}},
    {0x6616, 2, 14, C::Street, "Peak", {16,16,56,56,124,84,130,130,257}}
};

inline const Symbol *symbol(unsigned code)
{
    for (const auto &s : symbols)
        if (s.code == code)
            return &s;
    return nullptr;
}

inline void icon(C &out, P p, const Symbol &s)
{
    for (int j = -6; j <= 6; ++j)
        for (int i = -6; i <= 6; ++i) {
            const int extent = std::abs(i) + std::abs(j);
            if (extent > 11)
                continue;
            const bool border = std::max(std::abs(i), std::abs(j)) == 6;
            const bool ink = std::abs(i) <= 4 && std::abs(j) <= 4 && (s.rows[j+4] & (256 >> (i+4)));
            out.put(p.x + i, p.y + j, border ? C::Ink : ink ? C::Paper : s.color);
        }
}

// Patterns are anchored to world pixels to keep their phase stable while panning.
inline uint8_t surface(unsigned type, unsigned x, unsigned y)
{
    const unsigned i = (x + 10 * ((y / 15) & 1)) % 21, j = y % 15;
    switch (type) {
    case 0x51: // wetland: reed tufts and short water strokes
        if ((j == 7 && i >= 3 && i <= 11) || (j == 9 && i >= 5 && i <= 8))
            return C::Lake;
        if ((i == 7 && j >= 2 && j < 7) || (j >= 3 && j <= 6 && (i == j+1 || i+j == 13)))
            return C::Forest;
        return C::Park;
    case 0x50: return C::Forest;
    case 0x17: return C::Park;
    case 0x3c: case 0x3f: case 0x48: return C::Water;
    case 0x4f: return (i == 4 && j == 4) || (i == 10 && j == 7) ? C::Forest : C::Park;
    case 0x1c: return C::Park;
    case 0x4e: return ((x+y) & 7) == 0 ? C::Grid : C::Sand;
    case 0x52: return (i == 6 && j == 3) || (i == 8 && j == 4) ? C::Street : C::Rock;
    case 0x53: return (i == 3 && j == 4) || (i == 9 && j == 7) ? C::Street : C::Sand;
    case 0x1a: return (i == 7 && j >= 2 && j <= 7) || (j == 4 && i >= 5 && i <= 9) ? C::Street : C::Park;
    case 0x0c: return C::Sand;
    default: return C::Land;
    }
}
inline void key(C &out)
{
    struct Terrain { unsigned code; const char *name; };
    static constexpr Terrain areas[] = {{0x51,"Wetland"}, {0x3c,"Water"}, {0x50,"Forest"}, {0x4f,"Scrub"},
                                        {0x17,"Park / grass"}, {0x4e,"Farmland"}, {0x52,"Rock"}, {0x53,"Sand"},
                                        {0x1a,"Cemetery"}, {0x0c,"Industry"}};
    static_assert(std::size(symbols) == 20 && std::size(areas) == 10);
    memset(out.packed, 0x11, sizeof(out.packed));
    for (unsigned i = 0; i < std::size(symbols); ++i) {
        const auto &s = symbols[i];
        const int x = 9 + int(i/10)*108, y = 9 + 18*int(i%10);
        icon(out, {x,y}, s);
        label(out, x+10, y-6, s.name, C::Ink, C::Paper);
    }
    for (unsigned i = 0; i < std::size(areas); ++i) {
        const int y = 9 + 18*int(i);
        for (int j = -7; j <= 7; ++j)
            for (int k = 0; k < 18; ++k)
                out.put(213+k, y+j, surface(areas[i].code, k, j+7));
        label(out, 235, y-6, areas[i].name, C::Ink, C::Paper);
    }
}
} // namespace flipctl::carto
