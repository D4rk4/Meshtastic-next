// Fixed input state and one RGB565 memory LCD, matching the MUI comparison.
static void guestBenchmark(TestMesh &mesh, uint16_t *pixels)
{
    enum class Scenario { Full, Idle, Selection, Signal, Fleet, Sweep, Traverse, Rollover };
    auto bench = [&](const char *name, Scenario scenario) {
        constexpr int warmup = 5, count = 50;
        uint32_t times[count]{};
        unsigned bytes = 0, windows = 0;
        for (int i = 0; i < warmup + count; i++) {
            const bool full = scenario == Scenario::Full;
            emuForceFrame = full;
            const auto begin = esp_timer_get_time();
            Key key{};
            if (scenario == Scenario::Selection && i)
                key.code = (i & 1) ? Down : Up;
            if (scenario == Scenario::Traverse || scenario == Scenario::Rollover)
                key.code = Down;
            if (scenario == Scenario::Sweep) {
                mesh.peers.at(11).rssi = -120 + (i*37)%77;
                ++mesh.revision;
            }
            if (scenario == Scenario::Signal) {
                mesh.peers.at(11).rssi = (i & 1) ? -110 : -82;
                ++mesh.revision;
            }
            if (scenario == Scenario::Fleet) {
                for (int j = 0; j < 6; ++j) {
                    auto &p = mesh.peers.at(11 + j).position;
                    p.latitude = 424400000 + (j < 3 ? 30000 : -30000) + (i % 2) * 3000;
                    p.longitude = 192600000 + (j % 3 - 1) * 85000 + (i % 2) * 5000;
                }
                ++mesh.revision;
            }
            const auto *frame = update(mesh, key, scenario != Scenario::Idle);
            unsigned changed = 0, strips = 0;
            if (frame) {
                auto expand = [&](unsigned x, unsigned y, unsigned w, unsigned h) {
                    for (unsigned j = y; j < y + h; ++j)
                        frame->expand(j, pixels + 320 * j + x, x, w);
                    changed += 2 * w * h;
                    ++strips;
                };
                if (full)
                    expand(0, 0, 320, 240);
                else
                    frame->strips(expand);
            }
            const auto elapsed = esp_timer_get_time() - begin;
            if (i >= warmup) {
                times[i - warmup] = elapsed;
                bytes += changed;
                windows += strips;
            }
            delay(1);
        }
        emuForceFrame = false;
        esp_rom_printf("QA MAX %s us=%u min_heap=%u stack=%u\n", name, *std::max_element(times, times+count),
                       ESP.getMinFreeHeap(), uxTaskGetStackHighWaterMark(nullptr));
        std::sort(times, times + count);
        esp_rom_printf("QA BENCH %s n=%d p50_us=%u p95_us=%u bytes_total=%u windows=%u heap=%u psram=%u\n", name, count,
                       times[count / 2], times[count * 95 / 100], bytes, windows, ESP.getFreeHeap(), ESP.getFreePsram());
        if (scenario == Scenario::Full ? bytes != count * 320 * 240 * 2 || windows != count
                                       : scenario == Scenario::Idle ? bytes != 0 : bytes == 0)
            esp_rom_printf("QA INVALID bench=%s\n", name);
    };
    const auto peers = mesh.peers;
    mesh.peers.at(11).hopsAway = 0;
    std::strcpy(mesh.peers.at(13).user.long_name, "Sever");
    ++mesh.revision;
    auto step = [&](uint32_t code) { assert(update(mesh, {code}, true)); };
    esp_rom_printf("QA MEMORY before heap=%u psram=%u\n", ESP.getFreeHeap(), ESP.getFreePsram());
    step(HOME_KEY);
    bench("home", Scenario::Full);
    bench("idle-home", Scenario::Idle);
    step(Down);
    step(Down);
    const auto enter = esp_timer_get_time();
    step(Enter);
    esp_rom_printf("QA FIRST nodes us=%u\n", unsigned(esp_timer_get_time()-enter));
    bench("nodes", Scenario::Full);
    bench("selection", Scenario::Selection);
    bench("rssi", Scenario::Signal);
    bench("idle-nodes", Scenario::Idle);
    bench("rssi-varied", Scenario::Sweep);
    bench("traverse", Scenario::Traverse);
    // New labels on every scroll, crossing the five-row viewport.
    step(HOME_KEY);
    for(unsigned i=17;i<81;++i) {
        auto &node=mesh.peers[i];
        node=mesh.peers.at(11);
        node.id=i;
        node.lastHeard-=i*90;
        std::snprintf(node.user.short_name,sizeof(node.user.short_name),"%04u",i);
        std::snprintf(node.user.long_name,sizeof(node.user.long_name),"Waypoint %u",i);
    }
    ++mesh.revision;
    step(Down);
    step(Down);
    step(Enter);
    bench("scroll", Scenario::Rollover);
    mesh.peers=peers;
    ++mesh.revision;
    step(HOME_KEY);
    step(Up);
    step(Enter);
    bench("settings", Scenario::Full);
    bench("idle-settings", Scenario::Idle);
    bench("settings-traverse", Scenario::Traverse);
    const auto camera = mesh.camera;
    step(MAP_KEY);
    mesh.peers.erase(10);
    mesh.camera.setZoom(14);
    mesh.camera.focus(geo::project(424400000, 192600000));
    bench("fleet", Scenario::Fleet);
    mesh.camera = camera;
    mesh.peers = peers;
    mesh.peers.at(11).rssi = -96;
    ++mesh.revision;
    step(HOME_KEY);
}
