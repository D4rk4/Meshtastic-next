#pragma once
#include "active-tools-ui.h"
#include "chaos.h"
#include "meshwork-fixtures.h"
#include "parity-ui.h"
#include "profile-screens.h"
#include "settings-screens.h"
#include "setup-screens.h"

template <typename Step, typename Save, typename Idle>
void exerciseScreens(TestMesh &mesh, Step step, Save save, Idle idle, const char *path)
{
    FileSource card;
    if (path)
        card = FileSource(path);
    mesh.file = &card;
    mesh.maps.reset();
    mesh.mapDirty = mesh.stress = true;
    mesh.peers = TestMesh().peers;
    ++mesh.revision;
    step(HOME_KEY);
    step(Enter);
    for (unsigned i = 0; i < 14; ++i) {
        const auto *name = meshwork::testView(i);
        assert(name && name[0]);
        step();
        assert(lastScreen == Page::Work);
        save(name);
    }
    meshwork::testClear();
    step(HOME_KEY);
    mesh.settingsLocked = true;
    step(Up);
    step(Enter);
    assert(lastScreen == Page::Pin);
    step('7');
    save("pin");
    step(Enter);
    assert(mesh.settingsLocked && lastScreen == Page::Home);
    step(Enter);
    for (char c : std::string("1234"))
        step(c);
    step(Enter);
    assert(lastScreen == Page::Settings && !mesh.settingsLocked);
    step(Up);
    step(Up);
    step(Enter);
    assert(lastScreen == Page::Roles);
    save("roles");
    step(Escape);
    settingsScreens(mesh, step, save);
    settingsChaos(mesh, step);
    setupScreens(mesh, step, save);
    extraScreens(mesh, step, save);
    parityScreens(mesh, step, save);
    profileScreens(mesh, step, save);
    setupChaos(mesh, step);
    testActiveTools(mesh, step, save);
    step(HOME_KEY);
    step(REPLY_KEY);
    step(Enter);
    step(Right);
    assert(lastScreen == Page::QuickEdit);
    save("quick-reply-edit");
    step(HOME_KEY);
    navigationScenarios(mesh, step, save);
    waypointScreens(mesh, step, save);
    mesh.pair = true;
    step();
    save("pairing");
    mesh.pair = false;
    step();
    assert(lastScreen == Page::Home);
    for (unsigned i = 0; i < std::size(visits); ++i) {
        if (!visits[i])
            std::fprintf(stderr, "Missing controller page %u\n", i);
        assert(visits[i]);
    }
    printf("FlipCTL: %u/%u pages + pairing and lock\n", unsigned(std::size(visits)), unsigned(std::size(visits)));

    const auto count = Chaos::setting("M9_CHAOS_STEPS", 1000);
    Chaos chaos(Chaos::setting("M9_CHAOS_SEED", 0x4d39));
    constexpr uint32_t keys[] = {Left,     Up,        Down,      Right, Enter, Escape, Backspace, HOME_KEY, MAP_KEY,
                                 CHAT_KEY, REPLY_KEY, Diacritic, 'c',   'm',   'n',    'l',       '+',      '-',
                                 'd',      'x',       '9',       0,     ' ',   Enter,  Up,        Down};
    unsigned transitions = 0, fixes = 0, wraps = 0, idleFrames = 0;
    std::fprintf(stderr, "Screen chaos seed=%u steps=%u\n", chaos.seed, count);
    now = UINT32_MAX - 1000;
    for (; chaos.step < count; ++chaos.step) {
        const auto before = lastScreen;
        const uint32_t t = now;
        now += chaos.pick(1700);
        mesh.clock += chaos.pick(3);
        mesh.localFix = chaos.pick(4) != 0;
        const auto id = 11 + chaos.pick(48);
        switch (chaos.pick(14)) {
        case 0:
            mesh.peers.erase(id);
            ++mesh.revision;
            break;
        case 1:
        case 2: {
            auto &n = mesh.peers[id];
            n.id = id;
            n.lastHeard = mesh.clock;
            n.position = {422460000 + int(chaos.pick(900000)), 190910000 + int(chaos.pick(700000)), 4};
            ++mesh.revision;
            break;
        }
        case 3:
            mesh.locked = !mesh.locked;
            break;
        case 4:
            mesh.pair = !mesh.pair;
            break;
        case 5:
            mesh.settingsLocked = !mesh.settingsLocked;
            break;
        case 6:
            mesh.chat.messages.clear();
            break;
        case 7:
            mesh.chat.messages.push_back({"Мост 🌍\nMeeting at Zeta", false, 11});
            break;
        case 8:
            mesh.localFix = false;
            break;
        case 9:
            mesh.peers.at(10).position = {422460000 + int(chaos.pick(460000)), 190910000 + int(chaos.pick(600000)), 8};
            ++fixes;
            break;
        case 10:
            mesh.locked = mesh.pair = false;
            break;
        default:
            break;
        }
        const auto key = keys[chaos.pick(std::size(keys))];
        step(key, chaos.pick(5) == 0);
        if (chaos.step % 7 == 0) {
            now += 210;
            idleFrames += idle();
        }
        wraps += now < t;
        transitions += lastScreen != before;
        chaos.check(mesh.editor.cursor <= mesh.editor.text.size() && mesh.editor.text.size() <= Editor::limit, "editor bounds");
        chaos.check(mesh.editor.cursor == mesh.editor.text.size() ||
                        (uint8_t(mesh.editor.text[mesh.editor.cursor]) & 0xc0) != 0x80,
                    "UTF-8 cursor");
        chaos.check(mesh.camera.zoom() >= 1 && mesh.camera.zoom() <= 19, "zoom outside bounds");
        if (mesh.locked)
            chaos.check(mesh.current == Panel::Home, "locked content remained active");
    }
    mesh.locked = mesh.pair = mesh.settingsLocked = false;
    step(HOME_KEY);
    assert(lastScreen == Page::Home);
    printf("Screen chaos: seed=%u steps=%u transitions=%u fixes=%u wraps=%u idleFrames=%u\n", chaos.seed, count, transitions,
           fixes, wraps, idleFrames);
    mesh.maps.reset();
    mesh.file = nullptr;
}
