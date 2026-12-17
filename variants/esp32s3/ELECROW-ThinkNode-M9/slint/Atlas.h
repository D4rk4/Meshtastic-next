#pragma once

#include "GeoView.h"
#include <iterator>

namespace flipctl::geo
{
struct AllNodes {
    template <class N> bool operator()(const N &) const { return true; }
};
struct Atlas {
    View view;
    uint32_t target = 0;
    bool zoomKeys = false;

    template <class Node> static bool located(const Node &node)
    {
        const auto &p = node.position;
        return node.id && p.hasCoordinates() && valid(p.latitude, p.longitude);
    }

    template <class Node> bool focus(const Node *node)
    {
        if (!node || !located(*node))
            return false;
        view.focus(project(node->position.latitude, node->position.longitude));
        target = node->id;
        return true;
    }

    // NodeStore iteration order may change between packets. Cycle by numeric id.
    template <class Records, class Include = AllNodes> bool next(const Records &nodes, uint32_t own, Include allowed = {})
    {
        uint32_t first = 0, after = 0;
        for (const auto &entry : nodes) {
            const auto &node = entry.second;
            if (node.id == own || !allowed(node) || !located(node))
                continue;
            if (!first || node.id < first)
                first = node.id;
            if (node.id > target && (!after || node.id < after))
                after = node.id;
        }
        if (!first)
            return false;
        return focus(&nodes.find(after ? after : first)->second);
    }

    template <class Records, class Emit, class Include = AllNodes>
    unsigned visit(const Records &nodes, uint32_t own, unsigned capacity, int bottom, Emit emit, Include allowed = {}) const
    {
        unsigned visible = 0, emitted = 0;
        // Reserve slots for the focused node and self in dense areas. Draw the focus last.
        auto visibleNode = [&](uint32_t id) {
            const auto it = nodes.find(id);
            if (it == nodes.end() || (id != own && !allowed(it->second)) || !located(it->second))
                return false;
            const auto &p = it->second.position;
            auto at = view.pixel(project(p.latitude, p.longitude));
            return at.x >= 0 && at.x < width && at.y >= 0 && at.y < bottom;
        };
        const unsigned reserved = unsigned(visibleNode(own)) + unsigned(target != own && visibleNode(target));
        auto add = [&](const auto &node, bool priority) {
            if ((node.id != own && !allowed(node)) || !located(node))
                return;
            const auto pos = view.pixel(project(node.position.latitude, node.position.longitude));
            if (pos.x < 0 || pos.x >= width || pos.y < 0 || pos.y >= bottom)
                return;
            ++visible;
            if (emitted + (priority ? 0 : reserved) < capacity) {
                emit(node, pos);
                ++emitted;
            }
        };
        for (const auto &entry : nodes)
            if (entry.first != target && entry.first != own)
                add(entry.second, false);
        if (auto it = nodes.find(own); own != target && it != nodes.end())
            add(it->second, true);
        if (auto it = nodes.find(target); target && it != nodes.end())
            add(it->second, true);
        return visible;
    }

    template <class Records, class Output, class Include = AllNodes>
    unsigned markers(const Records &nodes, uint32_t own, Output &out, Include allowed = {}) const
    {
        out.count = 0;
        return visit(
            nodes, own, std::size(out.markers), 160,
            [&](const auto &node, Pixel pos) {
                out.markers[out.count++] = {pos.x, pos.y, (node.id == own ? 1U : 0U) | (node.id == target ? 2U : 0U)};
            },
            allowed);
    }
};
} // namespace flipctl::geo
