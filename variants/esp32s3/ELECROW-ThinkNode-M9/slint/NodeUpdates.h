#pragma once
#include <array>
#include <cstdint>

namespace flipctl
{
struct NodeUpdates {
    std::array<uint32_t, 16> ids{};
    unsigned count = 0;
    bool full = false;

    void note(uint32_t id)
    {
        if (full)
            return;
        for (unsigned i = 0; i < count; ++i)
            if (ids[i] == id)
                return;
        if (count < ids.size())
            ids[count++] = id;
        else
            full = true;
    }

    void clear()
    {
        count = 0;
        full = false;
    }
};
} // namespace flipctl
