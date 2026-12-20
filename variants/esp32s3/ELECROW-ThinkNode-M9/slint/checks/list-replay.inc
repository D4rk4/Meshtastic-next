#pragma once

#include "chaos.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

template <class Step, class Save> void listReplay(TestMesh &mesh, Step step, Save save)
{
    constexpr uint32_t firstId = 20, pool = 24;
    mesh.language = Language::English;
    mesh.light = false;
    mesh.clearPeers();
    NodeRecord self{};
    self.id = 10;
    self.position = {424400000, 192600000, 9};
    mesh.peers.emplace(self.id, self);

    auto peer = [&](uint32_t id) {
        const unsigned ordinal = id - firstId;
        NodeRecord node{};
        node.id = id;
        node.position = {424400000 + int(ordinal) * 6500, 192600000, 9};
        node.lastHeard = mesh.clock - 60 * (ordinal + 1);
        node.signalAt = now;
        node.signalValid = true;
        node.rssi = -50 - int(ordinal) * 3;
        node.snr = 5;
        node.hopsAway = ordinal % 2;
        node.hasKey = true;
        std::snprintf(node.user.short_name, sizeof(node.user.short_name), "N%02u", ordinal);
        const char *name = ordinal % 3 == 0 ? "A very long node title covering the row"
                           : ordinal % 3 == 1 ? "Север Ёж"
                                              : "Déjà vu — Été";
        std::snprintf(node.user.long_name, sizeof(node.user.long_name), "%s", name);
        return node;
    };

    step(HOME_KEY);
    step(Down);
    step(Down);
    step(Enter);
    assert(lastScreen == Page::Nodes && lastItems == 0 && lastIndex == 0);
    save("list-empty");
    step(Up);
    step(Down);
    step(Enter);
    assert(lastScreen == Page::Nodes && lastItems == 0 && lastIndex == 0);

    for (uint32_t id = firstId; id < firstId + 12; ++id)
        mesh.peers.emplace(id, peer(id));
    ++mesh.revision;
    step();
    assert(lastItems == 12 && lastIndex == 0);
    save("list-full");
    for (unsigned i = 1; i < 12; ++i) {
        step(Down);
        assert(lastIndex == i && lastItems == 12);
        if (i == 6)
            save("list-scroll-down");
    }
    step(Down);
    assert(lastIndex == 0);
    step(Up);
    assert(lastIndex == 11);
    for (unsigned i = 11; i; --i) {
        step(Up);
        assert(lastIndex == i - 1);
        if (i == 7)
            save("list-scroll-up");
    }

    for (unsigned i = 0; i < 5; ++i)
        step(Down);
    auto extra = peer(firstId + 12);
    extra.lastHeard = mesh.clock + 1;
    mesh.peers.emplace(extra.id, extra);
    ++mesh.revision;
    step();
    assert(lastItems == 13 && lastIndex == 6);
    save("list-insert");
    mesh.peers.erase(extra.id);
    ++mesh.revision;
    step();
    assert(lastItems == 12 && lastIndex == 5);
    mesh.peers.erase(firstId + 5);
    ++mesh.revision;
    step();
    assert(lastItems == 11 && lastIndex == 5);
    step(Enter);
    assert(lastScreen == Page::Detail);
    step(Enter);
    assert(lastScreen == Page::Chat && mesh.peer == firstId + 6);
    step(Escape);
    step(Escape);
    assert(lastScreen == Page::Nodes && lastIndex == 5);
    mesh.peers.emplace(firstId + 5, peer(firstId + 5));
    ++mesh.revision;
    step();
    assert(lastItems == 12 && lastIndex == 6);
    save("list-remove");

    for (unsigned i = 0; i < 6; ++i)
        step(Up);
    auto &live = mesh.peers.at(firstId);
    live.rssi = -83;
    live.signalAt = now;
    ++live.signalSequence;
    ++mesh.revision;
    step();
    save("list-signal");
    live.hopsAway = 2;
    ++mesh.revision;
    step();
    save("list-relayed");
    live.hopsAway = 0;
    live.signalAt = now - tools::signalLifetimeMs;
    ++mesh.revision;
    step();
    save("list-aged");
    live.rssi = 0;
    live.signalAt = now;
    ++live.signalSequence;
    ++mesh.revision;
    step();
    save("list-zero");
    mesh.clock += 3600;
    step();
    save("list-timestamps");
    mesh.clock -= 3600;
    mesh.light = true;
    mesh.language = Language::Russian;
    step();
    assert(lastScreen == Page::Nodes && lastItems == 12 && lastIndex == 0);
    save("list-inverted-ru");
    mesh.light = false;
    mesh.language = Language::German;
    step();
    save("list-german");
    mesh.language = Language::English;
    mesh.peers.at(firstId + 10).lastHeard = mesh.clock - 4000;
    mesh.peers.at(firstId + 11).lastHeard = 0;
    ++mesh.revision;
    step();
    step(Right);
    assert(lastScreen == Page::Filters && lastItems == 5);
    save("list-filters");
    step(Down);
    step(Enter);
    assert(lastScreen == Page::Nodes && lastItems == 10);
    save("list-online");
    mesh.clock += 4000;
    step();
    assert(lastItems == 0 && lastIndex == 0);
    save("list-online-expired");
    mesh.clock -= 4000;
    step();
    assert(lastItems == 10);
    step(Right);
    step(Down);
    step(Enter);
    assert(lastScreen == Page::Nodes && lastItems == 6);
    save("list-direct");
    live.hopsAway = 1;
    ++mesh.revision;
    step();
    assert(lastItems == 5);
    live.hopsAway = 0;
    ++mesh.revision;
    step();
    assert(lastItems == 6);
    step(Right);
    step(Up);
    step(Up);
    step(Enter);
    assert(lastScreen == Page::Nodes && lastItems == 12 && lastIndex == 0);

    auto order = [&] {
        std::vector<uint32_t> ids;
        for (const auto &[id, node] : mesh.peers)
            if (id && id != mesh.status().own)
                ids.push_back(id);
        std::sort(ids.begin(), ids.end(), [&](uint32_t a, uint32_t b) {
            const auto &left = mesh.peers.at(a), &right = mesh.peers.at(b);
            if (left.favorite != right.favorite)
                return left.favorite;
            return left.lastHeard == right.lastHeard ? a < b : left.lastHeard > right.lastHeard;
        });
        return ids;
    };
    Chaos chaos(Chaos::setting("M9_LIST_SEED", 0x4d394c));
    const unsigned runs = std::min(Chaos::setting("M9_LIST_STEPS", 128), 4096u);
    auto ids = order();
    unsigned selected = 0;
    for (chaos.step = 0; chaos.step < runs; ++chaos.step) {
        const unsigned action = chaos.pick(11);
        const uint32_t before = ids.empty() ? 0 : ids[selected];
        if (action < 2) {
            step(action ? Up : Down);
            if (!ids.empty())
                selected = (selected + (action ? ids.size() - 1 : 1)) % ids.size();
        } else if (action == 2) {
            step(Right);
            chaos.check(lastScreen == Page::Filters && lastItems == 5, "filter page");
            step(Down);
            step(Escape);
        } else if (action == 3 && !ids.empty()) {
            step(Enter);
            chaos.check(lastScreen == Page::Detail, "detail page");
            step(Enter);
            chaos.check(lastScreen == Page::Chat && mesh.peer == before, "selected peer");
            step(Escape);
            step(Escape);
        } else {
            const uint32_t id = firstId + chaos.pick(pool);
            if (action == 4) {
                if (mesh.peers.count(id))
                    mesh.peers.erase(id);
                else
                    mesh.peers.emplace(id, peer(id));
                ++mesh.revision;
            } else if (action == 5 && mesh.peers.count(id)) {
                auto &node = mesh.peers.at(id);
                node.lastHeard = mesh.clock - chaos.pick(5000);
                node.favorite = !node.favorite;
                ++mesh.revision;
            } else if (action == 6 && mesh.peers.count(id)) {
                auto &node = mesh.peers.at(id);
                node.rssi = int(chaos.pick(125)) - 124;
                node.hopsAway = chaos.pick(3);
                node.signalAt = now - (chaos.pick(2) ? tools::signalLifetimeMs : 0);
                node.signalValid = chaos.pick(2);
                ++node.signalSequence;
                ++mesh.revision;
            } else if (action == 7 && mesh.peers.count(id)) {
                auto &node = mesh.peers.at(id);
                std::snprintf(node.user.long_name, sizeof(node.user.long_name), "%s",
                              chaos.pick(2) ? "Мост через реку" : "A long name near the display edge");
                ++mesh.revision;
            } else if (action == 8) {
                mesh.clock += 1 + chaos.pick(1000);
            } else if (action == 9) {
                mesh.language = Language(chaos.pick(languages.size()));
            } else if (action == 10) {
                mesh.light = !mesh.light;
            }
            auto next = order();
            const auto found = std::find(next.begin(), next.end(), before);
            if (found != next.end())
                selected = unsigned(found - next.begin());
            else
                selected = next.empty() ? 0 : std::min(selected, unsigned(next.size() - 1));
            ids = std::move(next);
            step();
        }
        chaos.check(lastScreen == Page::Nodes, "node page");
        chaos.check(lastItems == ids.size(), "node count");
        chaos.check(lastIndex == selected, "selection");
    }
    save("list-chaos");
    std::printf("List replay: seed=%u, chaos=%u, peers=%u\n", chaos.seed, runs, unsigned(ids.size()));
}
