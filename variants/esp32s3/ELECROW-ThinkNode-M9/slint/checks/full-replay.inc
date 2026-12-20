#pragma once

#include "chaos.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>

// Replay full LCD refreshes from Screen::tick() in FlipCtl.cpp. Consecutive
// unchanged frames must match, and changed screens must match the reference
// renderer, including localized labels, status, selection, and node churn.
template <class Step, class Save> void fullReplayCases(TestMesh &mesh, Step step, Save save)
{
    constexpr uint32_t firstId = 20, count = 18, extraId = firstId + count;
    constexpr const char *names[] = {"A long station name near the screen edge", "Северный мост у реки", "Μακρινός κόμβος",
                                     "Été près de la frontière", "Çığlı Şehir İstasyonu", "Дуже далекий вузол"};
    constexpr uint16_t timeouts[] = {0, 5, 60, 900};
    Chaos chaos(Chaos::setting("M9_FULL_SEED", 0x4d3946));
    const unsigned runs = std::min(Chaos::setting("M9_FULL_STEPS", 192), 4096u);
    unsigned locale = chaos.pick(languages.size());
    unsigned mutation = 0;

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
        node.position = {424400000 + int(ordinal) * 6500, 192600000 + int(ordinal % 3) * 55000, 9};
        node.lastHeard = mesh.clock - ordinal * 120;
        node.signalAt = now;
        node.signalValid = true;
        node.rssi = -55 - int(ordinal) * 3;
        node.snr = 5;
        node.hopsAway = ordinal % 3;
        node.hasKey = true;
        std::snprintf(node.user.short_name, sizeof(node.user.short_name), "N%02u", ordinal);
        std::snprintf(node.user.long_name, sizeof(node.user.long_name), "%s", names[ordinal % std::size(names)]);
        return node;
    };
    for (uint32_t id = firstId; id < extraId; ++id)
        mesh.peers.emplace(id, peer(id));
    ++mesh.revision;

    auto exercise = [&](Page page, unsigned iterations) {
        for (unsigned i = 0; i < iterations; ++i, ++chaos.step) {
            const unsigned phase = i % 8;
            const unsigned before = lastIndex;
            uint32_t key = 0;
            if (phase < 6) {
                ++mutation;
                mesh.language = Language(locale++ % languages.size());
                mesh.clock += 137 + chaos.pick(300);
                mesh.tx = mutation & 1;
                mesh.gpsEnabled = mutation & 2;
                mesh.localFix = mutation & 4;
                mesh.role = mutation % 8;
                mesh.settings.screen_brightness = uint8_t(chaos.pick(256));
                mesh.settings.screen_timeout = timeouts[mutation % std::size(timeouts)];
                mesh.settings.alert_enabled = mutation & 1;
                mesh.lastRadio = {mutation % 4 ? now : now - tools::signalLifetimeMs, -125 + int(chaos.pick(101)),
                                  -18.0f + float(chaos.pick(27)), mutation % 3 != 0};
                mesh.peers.at(10).position.satellites = mutation % 12;

                auto &node = mesh.peers.at(firstId + chaos.pick(count));
                node.lastHeard = mesh.clock - chaos.pick(100000);
                node.favorite = chaos.pick(2);
                node.hopsAway = int(chaos.pick(5)) - 1;
                node.signalAt = mutation % 3 ? now : now - tools::signalLifetimeMs;
                node.signalValid = chaos.pick(2);
                node.rssi = -125 + int(chaos.pick(101));
                node.snr = -18.0f + float(chaos.pick(27));
                ++node.signalSequence;
                std::snprintf(node.user.long_name, sizeof(node.user.long_name), "%s", names[chaos.pick(std::size(names))]);
                if (page == Page::Nodes && i % 16 == 0) {
                    if (mesh.peers.count(extraId))
                        mesh.peers.erase(extraId);
                    else
                        mesh.peers.emplace(extraId, peer(extraId));
                }
                ++mesh.revision;
                if (phase == 0)
                    mesh.light = !mesh.light;
                if (phase == 0 || phase == 1 || phase == 3 || phase == 5)
                    key = phase == 5 ? Up : Down;
            }
            step(key);
            chaos.check(lastScreen == page, "screen");
            const unsigned expected = page == Page::Nodes ? unsigned(mesh.peers.size() - 1) : 6;
            chaos.check(lastItems == expected && lastIndex < lastItems, "items and selection bounds");
            if (page != Page::Nodes) {
                const unsigned selected = key == Down ? (before + 1) % expected
                                          : key == Up ? (before + expected - 1) % expected
                                                      : before;
                chaos.check(lastIndex == selected, "selection");
            }
        }
    };
    const auto section = [&](unsigned index) { return runs / 3 + (index < runs % 3); };

    step(HOME_KEY);
    chaos.check(lastScreen == Page::Home && lastIndex == 0, "home");
    exercise(Page::Home, section(0));
    save("full-home");

    step(HOME_KEY);
    step(Down);
    step(Down);
    step(Enter);
    chaos.check(lastScreen == Page::Nodes && lastItems == count, "nodes");
    const auto peers = mesh.peers;
    mesh.clearPeers();
    step();
    chaos.check(lastItems == 0 && lastIndex == 0, "empty nodes");
    step();
    step();
    save("full-empty");
    mesh.peers = peers;
    ++mesh.revision;
    step();
    chaos.check(lastItems == count, "restored nodes");
    exercise(Page::Nodes, section(1));
    save("full-nodes");

    step(HOME_KEY);
    step(Up);
    step(Enter);
    chaos.check(lastScreen == Page::Settings && lastIndex == 0, "settings");
    exercise(Page::Settings, section(2));
    save("full-settings");
    std::printf("Full replay: seed=%u, steps=%u\n", chaos.seed, runs);
}
