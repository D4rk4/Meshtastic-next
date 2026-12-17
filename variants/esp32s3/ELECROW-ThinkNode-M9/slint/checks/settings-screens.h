#pragma once

// Drive the real keyboard paths. Only persistence, radio and device callbacks
// are simulated. The same settings, signal and packet logic runs in Native.
template <typename Step, typename Save> void settingsScreens(TestMesh &mesh, Step step, Save save)
{
    auto expect = [&](Page page) { assert(lastScreen == page); };
    auto openSettings = [&] {
        step(HOME_KEY);
        step(Up);
        step(Enter);
        expect(Page::Settings);
    };
    auto info = [&](Action tool, const char *filename) {
        expect(Page::Info);
        assert(mesh.lastInfo == tool);
        save(filename);
        step(Escape);
    };
    openSettings();
    step(Down);
    for (unsigned level : {230, 255, 51, 102, 153, 204, 255}) {
        step(Enter);
        expect(Page::Settings);
        assert(mesh.settings.screen_brightness == level);
    }
    save("brightness");
    mesh.saveOk = false;
    step(Enter);
    assert(mesh.settings.screen_brightness == 255);
    save("save-error");
    mesh.saveOk = true;
    step(Down);
    for (unsigned timeout : {120, 0, 15, 30, 60}) {
        step(Enter);
        assert(mesh.status().timeout == int(timeout));
        if (!timeout)
            save("timeout-off");
    }
    step(Down);
    step(Enter);
    assert(!mesh.status().alerts);
    save("alerts-off");
    step(Enter);
    assert(mesh.status().alerts && mesh.saves == 15);
    step(Down);
    for (unsigned role = 0; role < 8; ++role) {
        step(Enter);
        expect(Page::Roles);
        for (unsigned count = 0; count < role; ++count)
            step(Down);
        save(("role-" + std::to_string(role)).c_str());
        step(Enter);
        expect(Page::Settings);
        assert(mesh.role == role);
    }
    step(Enter);
    step(Enter);
    assert(!mesh.role);
    step(Down);
    step(Enter);
    info(Action::Settings, "info");
    expect(Page::Settings);
    step(Down);
    step(Enter);
    expect(Page::Tools);
    step(Enter);
    info(Action::Detector, "detector");
    expect(Page::Tools);
    step(Down);
    step(Enter);
    info(Action::Scanner, "scanner");
    step(Down);
    step(Enter);
    expect(Page::Nodes);
    save("route-select");
    step(Enter);
    expect(Page::Detail);
    mesh.routeAvailable = false;
    step(Right);
    expect(Page::Detail);
    assert(!mesh.routeTarget);
    save("route-unavailable");
    mesh.routeAvailable = true;
    step(Right);
    assert(mesh.routeTarget == 11);
    info(Action::Route, "route");
    expect(Page::Detail);
    step(Escape);
    step(Escape);
    expect(Page::Tools);
    step(Down);
    step(Enter);
    expect(Page::Nodes);
    save("neighbors");
    step(Enter);
    expect(Page::Detail);
    step(Right);
    assert(mesh.routeTarget == 13 && mesh.peers.at(mesh.routeTarget).hopsAway == 0);
    step(Escape);
    step(Escape);
    step(Escape);
    expect(Page::Tools);
    // Seed 42: opening Trace route after Neighbors must select the first
    // entry in the new list, not the previous list's first direct peer.
    step(Up);
    step(Enter);
    expect(Page::Nodes);
    assert(lastIndex == 0);
    step(Enter);
    step(Right);
    assert(mesh.routeTarget == 11);
    step(Escape);
    step(Escape);
    step(Escape);
    step(Down);
    expect(Page::Tools);
    for (unsigned i = 0; i < 9; ++i)
        mesh.packets.append(11 + i, 1 + i, -92 - i);
    step(Down);
    step(Enter);
    info(Action::Statistics, "statistics");
    step(Down);
    step(Enter);
    info(Action::Packets, "packets");
    expect(Page::Tools);
    step(Escape);
    expect(Page::Settings);
    mesh.settingsLocked = true;
    step(Down);
    step(Enter);
    assert(mesh.saves == 15);
    step(GPS_KEY);
    step(PING_KEY);
    assert(mesh.gpsEnabled && !mesh.pings);
    mesh.settingsLocked = false;
    mesh.tx = false;
    step(PING_KEY);
    assert(!mesh.pings);
    mesh.tx = true;
    step(PING_KEY);
    assert(mesh.pings == 1);
    save("ping");
    mesh.gpsAvailable = false;
    step(GPS_KEY);
    assert(mesh.gpsEnabled);
    mesh.gpsAvailable = true;
    step(GPS_KEY);
    assert(!mesh.gpsEnabled);
    save("gps-off");
    step(GPS_KEY);
    assert(mesh.gpsEnabled);
    step(HOME_KEY);
    for (unsigned filter = 0; filter < 5; ++filter) {
        step(Down);
        step(Down);
        step(Enter);
        expect(Page::Nodes);
        step(Right);
        expect(Page::Filters);
        for (unsigned n = 0; lastIndex != filter && n < 5; ++n)
            step(Down);
        assert(lastIndex == filter);
        step(Enter);
        expect(Page::Nodes);
        assert(lastItems == (filter == 2 ? 2 : 6));
        save(("nodes-filter-" + std::to_string(filter)).c_str());
        step(HOME_KEY);
    }
    printf("Settings: 6/6, roles: 8/8, tools: 6/6, filters: 5/5, GPS and ping passed\n");
}

// Check each action against an independent menu model, including failures,
// dynamic values and asynchronous changes while the page is already open.
template <typename Step> void settingsChaos(TestMesh &mesh, Step step)
{
    Chaos chaos(Chaos::setting("M9_CHAOS_SEED", 0x4d39));
    const auto runs = Chaos::setting("M9_TOOLS_STEPS", 100);
    constexpr Action toolsByIndex[] = {Action::Detector, Action::Scanner,    Action::Route,
                                       Action::Home,     Action::Statistics, Action::Packets};
    for (; chaos.step < runs; ++chaos.step) {
        mesh.settingsLocked = false;
        mesh.saveOk = true;
        mesh.tx = true;
        mesh.routeAvailable = true;
        step(HOME_KEY);
        step(Up);
        step(Enter);
        chaos.check(lastScreen == Page::Settings, "settings dispatch");
        const auto setting = chaos.pick(6);
        for (unsigned n = 0; n < setting; ++n)
            step(Down);
        chaos.check(lastIndex == setting, "settings selection");
        if (!setting) {
            step(Enter);
            const auto tool = chaos.pick(6);
            for (unsigned n = 0; n < tool; ++n)
                step(Down);
            chaos.check(lastScreen == Page::Tools && lastIndex == tool, "tools selection");
            mesh.packets.append(10 + chaos.pick(60), chaos.pick(256), -int(chaos.pick(130)));
            const bool deny = chaos.pick(5) == 0;
            mesh.settingsLocked = deny;
            step(Enter);
            if (tool == 2 || tool == 3) {
                chaos.check(lastScreen == Page::Nodes, "peer selection");
                step(Enter);
                chaos.check(lastScreen == Page::Detail, "peer details");
                mesh.tx = chaos.pick(3) != 0;
                mesh.routeAvailable = chaos.pick(3) != 0;
                mesh.routeTarget = 0;
                step(Right);
                const bool sent = mesh.tx && mesh.routeAvailable && !deny;
                chaos.check(lastScreen == (sent ? Page::Info : Page::Detail), "route gating");
                chaos.check(mesh.routeTarget == (sent ? (tool == 2 ? 11U : 13U) : 0U), "route recipient");
            } else {
                chaos.check(lastScreen == (deny ? Page::Tools : Page::Info), "info gating");
                if (!deny)
                    chaos.check(mesh.lastInfo == toolsByIndex[tool], "wrong tool result");
            }
        } else if (setting <= 3) {
            const auto old = mesh.settings;
            const auto writes = mesh.saves;
            mesh.saveOk = chaos.pick(3) != 0;
            mesh.settingsLocked = chaos.pick(4) == 0;
            step(Enter);
            const auto &s = mesh.settings;
            const bool applied = mesh.saveOk && !mesh.settingsLocked;
            chaos.check(lastScreen == Page::Settings && lastIndex == setting, "setting cursor moved");
            chaos.check(mesh.saves == writes + !mesh.settingsLocked, "unexpected write");
            chaos.check((s.screen_brightness != old.screen_brightness) == (applied && setting == 1), "brightness");
            chaos.check((s.screen_timeout != old.screen_timeout) == (applied && setting == 2), "timeout");
            chaos.check((s.alert_enabled != old.alert_enabled) == (applied && setting == 3), "alert");
        } else if (setting == 4) {
            const auto role = chaos.pick(8), old = mesh.role;
            step(Enter);
            for (unsigned n = 0; n < role; ++n)
                step(Down);
            mesh.settingsLocked = chaos.pick(3) == 0;
            step(Enter);
            chaos.check(mesh.role == (mesh.settingsLocked ? old : role), "role selection");
            chaos.check(lastScreen == (mesh.settingsLocked ? Page::Roles : Page::Settings), "role result");
        } else {
            step(Enter);
            chaos.check(lastScreen == Page::Info && mesh.lastInfo == Action::Settings, "device info");
        }
    }
    mesh.settingsLocked = false;
    mesh.tx = mesh.gpsEnabled = mesh.routeAvailable = mesh.saveOk = true;
    step(HOME_KEY);
    printf("Settings chaos: seed=%u scenarios=%u\n", chaos.seed, runs);
}
