#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace flipctl::tools
{
struct RoutePath {
    std::array<uint32_t, 19> nodes{};
    uint32_t returnMask = 0;
    unsigned count = 0;

    void clear() { count = returnMask = 0; }
    void append(uint32_t node, bool returning)
    {
        if (count < nodes.size()) {
            nodes[count] = node;
            if (returning)
                returnMask |= uint32_t(1) << count;
            ++count;
        }
    }
    template <class Route> void set(const Route &route, uint32_t own, uint32_t target)
    {
        clear();
        append(own, false);
        for (unsigned i = 0; i < route.route_count && i < std::size(route.route); ++i)
            append(route.route[i], false);
        append(target, false);
        for (unsigned i = std::min<std::size_t>(route.route_back_count, std::size(route.route_back)); i; --i)
            append(route.route_back[i - 1], true);
        append(own, true);
    }
    uint32_t node(unsigned i) const { return i < count ? nodes[i] : 0; }
    bool returning(unsigned i) const { return i < count && (returnMask & (uint32_t(1) << i)); }
};
} // namespace flipctl::tools
