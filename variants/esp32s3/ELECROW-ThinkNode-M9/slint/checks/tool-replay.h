#pragma once

// Synthetic RF events exercise the same render path as the keyboard. The
// radio and the device preferences are never accessed by the host emulator.
template <typename Step, typename Save, typename Idle> void replayTools(TestMesh &mesh, Step step, Save save, Idle idle)
{
    const bool record = std::getenv("M9_RECORD_TOOLS");
    unsigned frame = 0;
    auto capture = [&] {
        if (record) {
            char path[40];
            std::snprintf(path, sizeof(path), "instrument-%03u", frame);
            save(path);
        }
        ++frame;
    };
    auto hold = [&](unsigned count) {
        while (count--) {
            now += 200;
            idle();
            capture();
        }
    };
    auto signal = [&](unsigned id, int value) {
        auto &peer = mesh.peers.at(id);
        peer.rssi = value;
        peer.snr = (value + 105) / 3.f;
        ++peer.signalSequence;
        peer.signalAt = now;
        peer.signalValid = true;
        peer.lastHeard = mesh.clock;
        ++mesh.revision;
    };
    constexpr int levels[] = {-113, -107, -105, -97,  -91, -96, -95, -83, -82, -70, -73, -79, -84, -89, -92, -99, -101, -108,
                              -115, -113, -110, -107, -97, -91, -83, -75, -71, -70, -79, -88, -84, -80, -91, -86, -81,  -78};
    mesh.settingsLocked = mesh.locked = mesh.pair = false;
    mesh.routeAvailable = mesh.tx = true;
    mesh.clock = 1700000060;
    mesh.peers = TestMesh().peers;
    ++mesh.revision;
    mesh.packets = {};
    // The preceding randomized sequence may leave a persistent node filter.
    step(HOME_KEY);
    step(Down);
    step(Down);
    step(Enter);
    step(Right);
    assert(lastScreen == Page::Filters);
    for (unsigned i = 0; lastIndex && i < 5; ++i)
        step(Up);
    step(Enter);
    assert(lastScreen == Page::Nodes && !lastIndex && lastItems == 6);
    step(HOME_KEY);
    step(Up);
    step(Enter);
    step(Enter);
    assert(lastScreen == Page::Tools);
    hold(6);
    step(Enter);
    assert(lastScreen == Page::Info && mesh.lastInfo == Action::Detector);
    now += 100;
    assert(!idle());
    unsigned peak = 0;
    for (unsigned i = 0; i < 22; ++i) {
        now += 150;
        signal(13, levels[i]);
        signal(16, levels[30 - i]);
        peak = std::max(peak, step());
        capture();
    }
    assert(peak > 0 && peak < 40000);
    save("detector-live");
    step(Escape);
    step(Down);
    step(Enter);
    assert(mesh.lastInfo == Action::Scanner);
    unsigned scannerPeak = 0;
    for (int value : levels) {
        now += 150;
        signal(13, value);
        scannerPeak = std::max(scannerPeak, step());
        capture();
    }
    assert(scannerPeak && scannerPeak < 50000);
    save("scanner-live");
    assert(step() == 0);
    step(Down);
    assert(lastScreen == Page::Info);
    step(Up);
    step(Escape);
    step(Down);
    step(Enter);
    step(Enter);
    mesh.tracing = true;
    step(Right);
    assert(lastScreen == Page::Info && mesh.routeTarget == 11);
    hold(12);
    mesh.tracing = false;
    step();
    save("route-complete");
    hold(6);
    step(Escape);
    step(Escape);
    step(Escape);
    step(Down);
    step(Enter);
    assert(lastScreen == Page::Nodes && lastItems == 2);
    for (unsigned i = 0; i < 10; ++i) {
        signal(13, levels[i * 2]);
        signal(16, levels[26 - i]);
        now += 150;
        step();
        capture();
    }
    save("neighbors-live");
    step(Enter);
    assert(lastScreen == Page::Detail);
    for (unsigned i = 0; i < std::size(levels); ++i) {
        signal(13, levels[i]);
        now += 150;
        step();
        if (i >= 16)
            capture();
    }
    save("node-live");
    step(Escape);
    step(Escape);
    step(Down);
    step(Enter);
    assert(lastScreen == Page::Info && mesh.lastInfo == Action::Statistics);
    hold(7);
    step(Down);
    save("stats-memory");
    hold(7);
    step(Escape);
    step(Down);
    step(Enter);
    assert(mesh.lastInfo == Action::Packets);
    save("packets-empty");
    constexpr unsigned ports[] = {1, 3, 4, 5, 67, 70};
    for (unsigned i = 0; i < 12; ++i) {
        mesh.packets.append(0x9e210060 + i % 4, ports[i % 6], levels[i], i != 8);
        now += 150;
        step();
        capture();
    }
    save("packets-live");
    assert(step() == 0);
    hold(4);
    step(HOME_KEY);
    printf("Tool replay: %u frames, peak LCD bytes detector=%u scanner=%u, static scanner/log=0\n", frame, peak, scannerPeak);
}
