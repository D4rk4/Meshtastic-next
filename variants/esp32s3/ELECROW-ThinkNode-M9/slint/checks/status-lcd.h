#pragma once
#include <cassert>
#include <cstdint>
#include <cstdio>

// Checking the expanded memory LCD catches both skipped status binding and missed partial updates.
// The empty outline of the battery must never pass as a complete status strip.
inline bool hasStatusFields(const uint16_t *pixels)
{
    auto text = [&](unsigned left, unsigned right) {
        for (unsigned y = 1; y < 15; ++y)
            for (unsigned x = left; x < right; ++x)
                if (pixels[320 * y + x] != pixels[0])
                    return true;
        return false;
    };
    return text(19, 97) && text(139, 181) && text(185, 247) && text(249, 294);
}
