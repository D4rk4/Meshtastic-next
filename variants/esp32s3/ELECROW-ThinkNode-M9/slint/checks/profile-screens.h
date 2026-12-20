#pragma once
// Exercise the real key paths and compositor with fake settings, no radio, broker or reboot.
template <class Step, class Save> void profileScreens(TestMesh &mesh, Step step, Save save)
{
    auto down = [&](unsigned n) {
        while (n--)
            step(Down);
    };
    auto start = [&](unsigned group) {
        step(HOME_KEY);
        step(Up);
        step(Enter);
        step(Right);
        assert(lastScreen == Page::Setup);
        down(group);
        step(Enter);
    };
    auto mqtt = [&] {
        start(3);
        down(2);
        step(Enter);
    };
    auto edit = [&](const char *v) {
        step(Enter);
        step(Backspace, true);
        while (*v)
            step(*v++);
        step(Enter);
    };
    auto commit = [&] {
        const auto before = mesh.profileWrites;
        step(Enter, true);
        step(Enter);
        assert(mesh.profileWrites == before);
        step(Enter, true);
        assert(mesh.profileWrites == before + 1);
    };
    auto film = [&](const char *name) {
        if (!std::getenv("M9_RECORD_NETWORK"))
            return;
        unsigned total = 0;
        for (unsigned i = 0; i < 24; i++) {
            now += 150;
            const auto sent = step();
            total += sent;
            char frame[48];
            std::snprintf(frame, sizeof(frame), "%s-%02u", name, i);
            save(frame);
        }
        printf("Profile animation %s: %u bytes / 24 frames\n", name, total);
    };
    mesh.seedProfiles();
    mesh.settingsLocked = mesh.locked = mesh.pair = false;
    mesh.saveOk = true;
    mesh.protectionBits = mesh.testCode = 0;
    start(2);
    down(3);
    step(Enter);
    down(4);
    step(Enter);
    step(Enter);
    step(Down);
    step(Enter);
    step(Down);
    edit("24");
    save("route-ch3");
    film("flow");
    step(Enter, true);
    save("route-verify");
    step(Escape);
    commit();
    assert(mesh.testRoutes[3].uplink && mesh.testRoutes[3].downlink && mesh.testRoutes[3].precision == 24);
    assert(!mesh.testRoutes[0].uplink && !mesh.testRoutes[0].downlink);

    mqtt();
    down(2);
    step(Enter);
    save("broker-channels");
    step(Enter);
    down(2);
    edit("32");
    save("route-limit");
    step(Escape);
    step(Escape);
    step(Escape);
    step(HOME_KEY);
    assert(mesh.testRoutes[0].precision == 13 && mesh.profileWrites == 1);
    mqtt();
    step(Enter);
    step(Down);
    step(Enter);
    assert(mesh.testBroker.host == mqtt_profile::defaultHost && mesh.testBroker.user == "meshdev");
    save("broker-default");
    edit("mesh.example");
    step(Down);
    edit("8883");
    step(Down);
    edit("M9");
    step(Down);
    step(Enter);
    for (char c : std::string("input-test"))
        step(c);
    save("broker-secret");
    step(Enter);
    save("broker-server");
    down(2);
    edit("msh/ME");
    step(Escape);
    down(3);
    step(Enter);
    save("broker-security");
    down(2);
    step(Enter);
    step(Enter);
    step(Down);
    step(Enter);
    step(Down);
    edit("13");
    step(Down);
    edit("7200");
    save("broker-location");
    step(Enter, true);
    save("broker-verify");
    step(Enter);
    assert(!mesh.testBroker.enabled && !mesh.passwordSubmitted);
    save("broker-tls-warning");
    step(Enter, true);
    assert(mesh.testBroker.enabled && mesh.testBroker.tls && mesh.testBroker.encryption && mesh.testBroker.location);
    assert(mesh.testBroker.root == "msh/ME" && mesh.testBroker.interval == 7200 && mesh.testBroker.precision == 13 &&
           mesh.passwordSubmitted);
    mqtt();
    save("broker-main");
    film("broker");
    step(Down);
    step(Enter);
    edit("other.example");
    step(Enter, true);
    step(Enter, true);
    assert(mesh.testBroker.host == "mesh.example");

    start(1);
    step(Up);
    step(Enter);
    edit("4");
    step(Down);
    edit("20");
    save("lora-power");
    film("lora");
    step(Down);
    step(Enter);
    step(Down);
    step(Enter);
    step(Enter);
    step(Down);
    step(Enter);
    save("lora-modem");
    step(Escape);
    down(2);
    step(Enter);
    save("lora-privacy");
    commit();
    assert(mesh.testRadio.hopLimit == 4 && mesh.testRadio.txPower == 20 && !mesh.testRadio.usePreset);
    assert(mesh.testRadio.bandwidth == 500 && mesh.testRadio.spreadFactor == 12 && mesh.testRadio.configOkToMqtt);

    start(4);
    step(Down);
    edit("150");
    step(Down);
    edit("300");
    step(Down);
    edit("3600");
    save("smart-main");
    film("smart");
    down(3);
    step(Enter);
    step(Enter);
    save("smart-fields");
    commit();
    assert(mesh.testPosition.smartInterval == 300 && mesh.testPosition.smartDistance == 150 &&
           mesh.testPosition.broadcastInterval == 3600);
    assert(!(mesh.testPosition.flags & 1));
    start(4);
    step(Enter);
    step(Enter, true);
    save("smart-verify");
    mesh.settingsLocked = true;
    step(Enter, true);
    assert(mesh.testPosition.smartEnabled && lastScreen == Page::Home);
    mesh.settingsLocked = false;
    const auto persisted = mesh.profileWrites;
    for (unsigned language = 0; language < languages.size(); ++language) {
        mesh.language = Language(language);
        mqtt();
        if (mesh.language == Language::Russian)
            save("broker-ru");
        step(Down);
        step(Enter);
        step(Up);
        step(Up);
        step(Enter);
        step(Enter, true);
        if (mesh.language == Language::Russian)
            save("reset-ru");
        step(Escape);
        start(4);
        if (mesh.language == Language::Russian)
            save("smart-ru");
        assert(mesh.profileWrites == persisted);
    }
    mesh.language = Language::English;
    step(HOME_KEY);
    printf("Profile UI: broker, channel routing, radio, position and cancellation passed\n");
}
