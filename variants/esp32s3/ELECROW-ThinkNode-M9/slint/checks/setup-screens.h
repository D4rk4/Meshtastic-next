#pragma once
template <class Step, class Save> void setupScreens(TestMesh &mesh, Step step, Save save)
{
    auto type = [&](const char *s) {
        while (*s)
            step(*s++);
    };
    auto open = [&] {
        step(HOME_KEY);
        step(Up);
        step(Enter);
        step(Right);
        assert(lastScreen == Page::Setup);
    };
    {
        Setup panel(mesh);
        slint::ListFrame::Storage storage;
        const auto checkIcons = [&] {
            std::array<Icon, 6> icons{};
            slint::Frame f{};
            slint::ListFrame ui(f, icons, storage);
            panel.draw(ui);
            ui.finish();
            for (unsigned i = 0; i < icons.size(); ++i) {
                assert(!icons[i].empty());
                for (unsigned j = 0; j < i; ++j)
                    assert(icons[i].data() != icons[j].data());
            }
        };
        checkIcons();
        panel.key({Up});
        checkIcons();
    }
    open();
    save("setup");
    step(Enter);
    save("owner");
    step(Enter);
    step(Backspace, true);
    type("ZETA");
    save("owner-edit");
    step(Enter);
    assert(mesh.setting(Pref::ShortName, 0) == "ZETA");
    step(Escape);
    step(Down);
    step(Enter);
    save("radio");
    step(Enter);
    save("region");
    step(Up);
    step(Enter);
    step(Enter);
    assert(mesh.writes == 1);
    step(Escape);
    step(Down);
    step(Enter);
    step(Down);
    step(Enter);
    assert(mesh.setting(Pref::Preset, 0) == "LONG_SLOW");
    step(Down);
    step(Enter);
    step(Backspace);
    type("105");
    step(Enter);
    assert(mesh.writes == 2);
    step(Backspace);
    step(Enter);
    assert(mesh.setting(Pref::Slot, 0) == "10");
    step(Escape);
    step(Down);
    step(Enter);
    step(Down);
    step(Enter);
    step(Enter);
    type("Zeta");
    step(Enter);
    assert(mesh.names[1] == "Zeta");
    step(Down);
    save("channel");
    step(Enter);
    type("Inherit");
    step(Enter);
    step(Enter, true);
    step(Down);
    step(Enter);
    step(Down);
    step(Enter);
    assert(mesh.setting(Pref::ChannelMute, 1) == "On");
    step(Down);
    step(Enter);
    step(Enter);
    assert(!mesh.names[1].empty());
    step(Enter, true);
    assert(mesh.names[1].empty());
    step(Escape);
    step(Escape);
    step(Down);
    step(Enter);
    save("wifi");
    step(Down);
    step(Enter);
    save("wifi-open");
    step(Enter);
    save("wifi-scan-progress");
    mesh.testScan = {WifiScanResult::State::Ready,
                     {{"Guest", WifiProfile::Method::Open, -42},
                      {"Team", WifiProfile::Method::Personal, -53},
                      {"Campus", WifiProfile::Method::Peap, -63}}};
    // Hardware refreshes scans without a key. An overlay-only tick used to miss this transition.
    now += 449;
    assert(!update(mesh));
    now += 1;
    assert(step(0, false, false) > 0);
    assert(!update(mesh));
    save("wifi-scan");
    step(Down);
    step(Enter);
    save("wifi-personal");
    step(Enter);
    mesh.testScan = {WifiScanResult::State::Ready,
                     {{"Guest", WifiProfile::Method::Open, -42},
                      {"Team", WifiProfile::Method::Personal, -53},
                      {"Campus", WifiProfile::Method::Peap, -63}}};
    step(Down);
    step(Down);
    step(Enter);
    save("wifi-peap");
    step(Down);
    step(Enter);
    save("wifi-ttls");
    const auto language = mesh.language;
    mesh.language = Language::Russian;
    step();
    save("wifi-ttls-ru");
    mesh.language = language;
    step();
    for (unsigned i = 0; i < 7; ++i)
        step(Down);
    save("wifi-enterprise-fields");
    step(Enter);
    type("simulated");
    save("private");
    save("wifi-private");
    step(Escape);
    step(Escape);
    step(Enter, true);
    step(Escape);
    step(Down);
    step(Down);
    step(Enter);
    step(Down);
    step(Enter);
    type("010203");
    step(Enter);
    type("010203");
    step(Enter);
    assert(mesh.protectionBits == 5);
    save("secure");
    mesh.gate.sleep();
    step(HOME_KEY);
    step(MAP_KEY);
    type("010");
    save("locked");
    assert(mesh.screenLocked());
    type("203");
    step(Enter);
    assert(!mesh.screenLocked());
    open();
    step(Up);
    save("setup-bottom");
    step(Enter);
    save("power");
    step(Enter);
    step(Enter);
    assert(!mesh.operations);
    step(Escape);
    step(Down);
    step(Enter);
    step(Enter, true);
    assert(mesh.operations == 1 && mesh.lastOperation == DeviceOp::Shutdown);
    step(Escape);
    step(Up);
    step(Enter);
    save("storage");
    step(Enter);
    step(Enter, true);
    assert(mesh.operations == 1);
    type("010203");
    step(Enter);
    save("backup-warning");
    step(Escape);
    assert(mesh.operations == 1);
    step(Up);
    step(Up);
    step(Up);
    step(Enter);
    step(Enter);
    assert(!mesh.transfer.active);
    step(Enter, true);
    assert(mesh.transfer.active);
    mesh.transfer.phase = MapTransferPhase::Complete;
    mesh.transfer.active = false;
    step();
    save("map-received");
    step(Escape);
    step(Enter);
    step(Enter, true);
    assert(mesh.transfer.active);
    step(HOME_KEY);
    assert(!mesh.transfer.active);
    open();
    step(Up);
    step(Up);
    step(Up);
    step(Enter);
    save("appearance");
    step(Down);
    step(Enter);
    save("languages");
    step(Up);
    step(Escape);
    assert(mesh.uiLanguage() == Language::English);
    step(Enter);
    step(Down);
    mesh.saveOk = false;
    step(Enter);
    mesh.saveOk = true;
    assert(mesh.uiLanguage() == Language::English);
    step(Escape);
    for (unsigned i = 1; i <= languages.size(); ++i) {
        step(Enter);
        step(Down);
        if (i == 5 || i == 11 || i == 17 || i == 21)
            save((std::string("languages-") + std::to_string(i)).c_str());
        step(Enter);
        const auto expected = Language(i % languages.size());
        assert(mesh.uiLanguage() == expected);
        step();
        save((std::string("appearance-") + localeInfo(expected).code).c_str());
        step(Escape);
        save((std::string("setup-") + localeInfo(expected).code).c_str());
        step(HOME_KEY);
        save((std::string("home-") + localeInfo(expected).code).c_str());
        step(Up);
        step(Enter);
        save((std::string("settings-") + localeInfo(expected).code).c_str());
        step(Enter);
        save((std::string("tools-") + localeInfo(expected).code).c_str());
        step(Escape);
        step(Right);
        step(Up);
        step(Up);
        step(Enter);
        step(Down);
        step(Up);
        step(Enter);
        if (mesh.testCode) {
            type("010203");
            step(Enter);
        }
        save((std::string("warning-") + localeInfo(expected).code).c_str());
        step(Escape);
        step(Escape);
        step(Up);
        step(Enter);
        step(Down);
    }
    step(Down);
    step(Enter);
    assert(mesh.light);
    save("theme");
    step(Enter);
    assert(!mesh.light && mesh.uiLanguage() == Language::English);
    mesh.protectionBits = mesh.testCode = 0;
    step(HOME_KEY);
    for (unsigned i = 0; i < 4; ++i) {
        open();
        step(Up);
        step(Enter);
        for (unsigned j = 0; j < i; ++j)
            step(Down);
        const auto n = mesh.operations;
        step(Enter);
        step(Enter);
        assert(mesh.operations == n);
        step(Escape);
        step(Enter);
        step(Enter, true);
        constexpr DeviceOp power[] = {DeviceOp::Reboot, DeviceOp::Shutdown, DeviceOp::Program, DeviceOp::ResetConfig};
        assert(mesh.operations == n + 1 && mesh.lastOperation == power[i]);
    }
    for (unsigned i = 0; i < 7; ++i) {
        if (i == 5)
            continue;
        open();
        step(Up);
        step(Up);
        step(Enter);
        for (unsigned j = 0; j < i + (i >= 5 ? 3 : 0); ++j)
            step(Down);
        const auto n = mesh.operations;
        step(Enter);
        if (i != 2) {
            assert(mesh.operations == n);
            step(Enter, true);
        }
        constexpr DeviceOp storage[] = {DeviceOp::Backup, DeviceOp::Restore,    DeviceOp::Mount, DeviceOp::Eject,
                                        DeviceOp::Import, DeviceOp::FileServer, DeviceOp::Repair};
        assert(mesh.operations == n + 1 && mesh.lastOperation == storage[i]);
        if (i == 4)
            save("chat-import");
    }
    step(HOME_KEY);
    printf("Setup: owner, radio, slots, network, PIN, wake, confirmation passed\n");
}

template <class Step, class Save> void extraScreens(TestMesh &mesh, Step step, Save save)
{
    step(HOME_KEY);
    step(Down);
    step(Down);
    step(Enter);
    step('n');
    assert(lastScreen == Page::Find);
    for (char c : std::string("bridge"))
        step(c);
    step(Up);
    save("find-node");
    step(Enter);
    step(Enter);
    assert(lastScreen == Page::Detail);
    step(Down);
    assert(lastScreen == Page::Sensors);
    step('f');
    assert(mesh.peers.at(11).favorite);
    save("sensors");
    step('f');
    step(Escape);
    step(Escape);
    step(Right);
    assert(lastScreen == Page::Filters);
    step(Down);
    step(Down);
    step(Right);
    save("combined");
    step(Escape);
    step(Right);
    for (unsigned i = 0; lastIndex && i < 5; ++i)
        step(Up);
    step(Enter);
    step(CHAT_KEY);
    step(Backspace);
    assert(lastScreen == Page::Delete);
    save("delete-chat");
    auto previous = mesh.chat;
    const auto n = mesh.operations;
    step(Enter);
    assert(mesh.operations == n);
    step(Enter, true);
    assert(mesh.operations == n + 1 && mesh.chat.messages.empty() && mesh.lastOperation == DeviceOp::DeleteChat);
    mesh.chat = previous;
    step(HOME_KEY);
}

template <class Step> void setupChaos(TestMesh &mesh, Step step)
{
    Chaos chaos(Chaos::setting("M9_CHAOS_SEED", 19769));
    const auto runs = Chaos::setting("M9_SETUP_STEPS", 100);
    constexpr uint32_t keys[] = {Up, Down, Left, Right, Backspace, 'x', '9', ' ', Enter, Escape, Diacritic, Enter};
    for (; chaos.step < runs; ++chaos.step) {
        mesh.settingsLocked = mesh.locked = false;
        mesh.saveOk = true;
        step(HOME_KEY);
        chaos.check(!mesh.scanning, "Wi-Fi scan left running");
        step(Up);
        step(Enter);
        step(Right);
        chaos.check(lastScreen == Page::Setup, "setup unreachable");
        const auto area = chaos.pick(9);
        for (unsigned i = 0; i < area; ++i)
            step(Down);
        step(Enter);
        const auto previous = mesh.operations, writes = mesh.writes, profiles = mesh.profileWrites,
                   wifiWrites = mesh.enterpriseWrites;
        mesh.saveOk = false;
        for (unsigned i = 0; i < 10; ++i) {
            const auto code = keys[chaos.pick(std::size(keys))];
            if (lastScreen != Page::Setup)
                break;
            step(code, chaos.pick(2) != 0);
        }
        chaos.check(mesh.operations == previous && mesh.writes == writes && mesh.profileWrites == profiles &&
                        mesh.enterpriseWrites == wifiWrites,
                    "failed persistence applied");
        mesh.settingsLocked = true;
        mesh.saveOk = true;
        if (lastScreen == Page::Setup)
            step(Enter, true);
        chaos.check(mesh.operations == previous && mesh.writes == writes && mesh.profileWrites == profiles &&
                        mesh.enterpriseWrites == wifiWrites,
                    "lock bypass");
    }
    mesh.settingsLocked = false;
    step(HOME_KEY);
    chaos.check(!mesh.scanning, "Wi-Fi scan left running");
    printf("Setup chaos: seed=%u scenarios=%u\n", chaos.seed, runs);
}
