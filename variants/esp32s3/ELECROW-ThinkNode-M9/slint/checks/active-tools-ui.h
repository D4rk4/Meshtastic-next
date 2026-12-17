#pragma once

// Exercise explicit tool controls through the real Screen and a fake radio.
// Time is advanced deterministically; no network or device is accessed.
template <typename Step, typename Save> void testActiveTools(TestMesh &mesh, Step step, Save save)
{
    using Mode = tools::ActiveTools::Mode;
    mesh.settingsLocked = mesh.locked = mesh.pair = false;
    mesh.protectionBits = 0;
    mesh.tx = true;
    mesh.active.stop();
    mesh.detectorPings = mesh.requests = 0;
    mesh.peers = TestMesh().peers;
    mesh.packets = {};
    ++mesh.revision;
    auto toolsMenu = [&] {
        step(HOME_KEY);
        step(Up);
        step(Enter);
        step(Enter);
        assert(lastScreen == Page::Tools);
    };
    auto detector = [&] {
        toolsMenu();
        step(Enter);
        assert(lastScreen == Page::Info && mesh.lastInfo == Action::Detector);
    };
    detector();
    assert(!mesh.detectorPings);
    step(' ');
    assert(mesh.detectorPings == 1 && mesh.active.mode() == Mode::Detector);
    save("detector-active");
    now += 59900;
    step();
    assert(mesh.detectorPings == 1);
    now += 50;
    step();
    assert(mesh.detectorPings == 2);
    assert(mesh.active.observe(11, UINT32_MAX, 4, 10, now));
    assert(mesh.active.lastHeard() == 11);
    assert(mesh.active.mode() == Mode::Detector);
    assert(mesh.active.observe(11, 10, 4, 10, now));
    step();
    assert(mesh.active.mode() == Mode::Idle && mesh.active.confirmed() == 1);
    step(Down);
    save("detector-contact");
    step(Up);
    step(' ');
    assert(mesh.detectorPings == 3 && mesh.active.mode() == Mode::Detector);
    step(' ');
    assert(mesh.detectorPings == 3 && mesh.active.mode() == Mode::Idle);
    now += 60000;
    step();
    assert(mesh.detectorPings == 3);
    step(' ');
    assert(mesh.detectorPings == 4);
    step(Escape);
    assert(lastScreen == Page::Tools && mesh.active.mode() == Mode::Idle);
    now += 60000;
    step();
    assert(mesh.detectorPings == 4);

    step(Enter);
    step(' ');
    assert(mesh.detectorPings == 5 && mesh.active.mode() == Mode::Detector);
    mesh.tx = false;
    now += 60000;
    step();
    assert(mesh.detectorPings == 5 && mesh.active.mode() == Mode::Idle);
    mesh.tx = true;
    step(' ');
    assert(mesh.detectorPings == 6);
    mesh.locked = true;
    now += 60000;
    step();
    assert(mesh.detectorPings == 6 && mesh.active.mode() == Mode::Idle);
    mesh.locked = false;
    detector();
    step(' ');
    assert(mesh.detectorPings == 7);
    mesh.pair = true;
    now += 60000;
    step();
    assert(mesh.detectorPings == 7 && mesh.active.mode() == Mode::Idle);
    mesh.pair = false;
    detector();
    step(' ');
    assert(mesh.detectorPings == 8);
    mesh.protectionBits = 1;
    mesh.gate.sleep();
    now += 60000;
    step();
    assert(mesh.detectorPings == 8 && mesh.active.mode() == Mode::Idle);
    mesh.protectionBits = 0;
    step(HOME_KEY);
    now += 60000;
    step();
    assert(mesh.detectorPings == 8);

    toolsMenu();
    step(Down);
    step(Enter);
    assert(lastScreen == Page::Info && mesh.lastInfo == Action::Scanner);
    step(' ');
    assert(mesh.requests == 1 && mesh.active.mode() == Mode::Scanner && mesh.active.sent() == 1);
    assert(!mesh.active.observeScan(12, 10, 1, 10, -95, 4, true, now));
    assert(!mesh.active.observeScan(13, 10, 1, 10, -95, 4, false, now));
    auto &scanPeer = mesh.peers.at(13);
    scanPeer.rssi = -95;
    scanPeer.snr = 4;
    scanPeer.signalAt = now;
    scanPeer.signalValid = true;
    scanPeer.lastHeard = mesh.status().now;
    ++scanPeer.signalSequence;
    ++mesh.revision;
    assert(mesh.active.observeScan(13, 10, 1, 10, -95, 4, true, now));
    step();
    assert(mesh.active.mode() == Mode::Idle);
    save("scanner-reply");
    step(Escape);
    assert(lastScreen == Page::Tools && !mesh.active.scanSample() && !mesh.active.total());
    step(Enter);
    assert(lastScreen == Page::Info && mesh.lastInfo == Action::Scanner);
    step('R');
    assert(mesh.requests == 2 && mesh.active.mode() == Mode::Scanner);
    save("scanner-active");
    now += 4949;
    step();
    assert(mesh.requests == 2);
    now += 1;
    step();
    assert(mesh.requests == 3);
    for (unsigned i = 0; i < 4; ++i) {
        now += 4950;
        step();
    }
    assert(mesh.requests == 7 && mesh.active.mode() == Mode::Scanner && mesh.active.sent() == 6);
    assert(mesh.active.observeScan(13, 10, 6, 10, -90, 2, true, now));
    assert(!mesh.active.observeScan(13, 10, 6, 10, -90, 2, true, now));
    assert(mesh.active.observeScan(13, 10, 7, 10, -90, 2, true, now));
    for (uint32_t id = 2; id <= 5; ++id)
        assert(mesh.active.observeScan(13, 10, id, 10, -90, 2, true, now));
    step();
    assert(mesh.active.mode() == Mode::Idle);
    now += 10000;
    step();
    assert(mesh.requests == 7);
    step('R');
    assert(mesh.requests == 8 && mesh.active.mode() == Mode::Scanner);
    step(Down);
    assert(mesh.active.mode() == Mode::Idle);
    now += 10000;
    step();
    assert(mesh.requests == 8);
    step(Escape);
    for (unsigned i = 0; i < 4; ++i)
        step(Down);
    step(Enter);
    assert(lastScreen == Page::Info && mesh.lastInfo == Action::Packets);
    for (unsigned i = 0; i < 207; ++i) {
        if (i == 200) {
            tools::PacketLog::Extra extra{};
            extra.towardsCount = 2;
            extra.towards[0] = 0x11223344;
            extra.towards[1] = 0x55667788;
            extra.backCount = 1;
            extra.back[0] = 0x99aabbcc;
            mesh.packets.append(13, 70, -95, true, 16, 1, 1700000000, 7.5f, 0x12345678, extra);
        } else {
            mesh.packets.append(100 + i, 3, -95);
        }
    }
    step();
    assert(mesh.packets.count() == 207 && mesh.packets.size() == 200);
    for (unsigned i = 0; i < 6; ++i)
        step(Down);
    save("packet-page-2");
    step(Enter);
    save("packet-details");
    step(Escape);
    step('C');
    assert(mesh.packets.count() == 0 && mesh.packets.size() == 0 && mesh.packets.statisticsCount() == 207);
    mesh.packets.append(11, 67, -90);
    step(Escape);
    step(Up);
    step(Enter);
    assert(lastScreen == Page::Info && mesh.lastInfo == Action::Statistics);
    step(Down);
    step(Down);
    save("packet-statistics");
    step('C');
    assert(mesh.packets.size() == 1 && mesh.packets.statisticsCount() == 0);
    step(HOME_KEY);
    assert(lastScreen == Page::Home && mesh.active.mode() == Mode::Idle);
    mesh.packets = {};
    std::printf("Active tools UI: bounded scan, cancel gates and log paging passed\n");
}
