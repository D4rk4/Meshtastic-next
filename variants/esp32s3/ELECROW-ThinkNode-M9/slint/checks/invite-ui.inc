// Confirming or rejecting is local. No navigation key or repeated short Enter
// may import a key.
static void test_invite_ui_guards(TestMesh &mesh)
{
    using namespace flipctl;
    using namespace flipctl::invite;
    mesh.invitation = {State::Incoming, Error::None, 11, 1, 2, true, "Team"};
    mesh.checkedPeer = 11;
    Setup test(mesh);
    test.incoming();
    test.key({Enter});
    test.key({Enter});
    assert(mesh.invitation.state == State::Incoming);
    test.key({Escape});
    assert(mesh.invitation.state == State::Rejected);
    mesh.invitation.state = State::Incoming;
    Setup stale(mesh);
    assert(stale.incoming());
    ++mesh.invitation.generation;
    stale.key({Enter, true});
    assert(mesh.invitation.state == State::Incoming);
    mesh.invitation = {};
}

// Both LCD views exercise the same protocol via an in-memory mesh. A radio ACK
// never commits a channel.
template <class Step, class Save> static void inviteScreens(TestMesh &mesh, Step step, Save save, bool receiver)
{
    using namespace flipctl::invite;
    test_invite_ui_guards(mesh);
    std::deque<invite_test::Frame> packets;
    invite_test::Peer sender(10, 11, packets);
    invite_test::Peer target(sender.other, sender.id, packets);
    mesh.endpoint = receiver ? &target : &sender;
    mesh.checkedPeer = mesh.endpoint->other;
    if (!receiver) {
        InvitePanel stale(mesh, 3, false);
        stale.key({Enter});
        ++mesh.version;
        stale.key({Enter, true});
        assert(packets.empty());
    }
    if (receiver) {
        mesh.names[3].clear();
        std::strcpy(mesh.peers.at(10).user.short_name, "BASE");
        assert(sender.session.start(3, 11, sender.revision(sender.source)));
    }
    step(HOME_KEY);
    if (!receiver) {
        step(Down);
        step(Down);
        step(Down);
        step(Enter);
        step(Down);
        assert(lastScreen == Page::Channels);
        step(Right);
        step(Up);
    }
    save("invite-00");
    if (!receiver)
        step(Enter);
    save("invite-01");
    if (!receiver) {
        step(Enter);
        assert(packets.empty());
    }
    save("invite-02");
    if (!receiver) {
        step(Enter, true);
        assert(sender.session.view().state == State::Waiting);
    }
    unsigned animated = 0;
    for (int i = 0; i < 18; i++) {
        if (i == 5)
            invite_test::deliver(packets, sender, target);
        now += 150;
        const auto transferred = step();
        if (i > 0 && i < 13)
            animated += transferred;
        if (i == 8) {
            assert(target.session.view().state == State::Incoming);
            assert(!target.installed);
            if (receiver) {
                assert(lastScreen == Page::Setup);
                step(Enter);
                assert(!target.installed);
            }
        }
        if (i == 13) {
            if (receiver)
                step(Enter, true);
            else
                assert(target.session.respond(true, target.session.view().generation));
            assert(target.installed && sender.session.view().state == State::Waiting);
        }
        if (i == 15) {
            invite_test::deliver(packets, sender, target);
            step();
            assert(sender.session.view().state == State::Imported && target.writes == 1);
        }
        char file[32];
        snprintf(file, sizeof(file), "invite-%02d", i + 3);
        save(file);
    }
    if (receiver) {
        assert(mesh.names[2] == "Team" && mesh.names[0] == "LongFast");
        step(HOME_KEY);
        step(Down);
        step(Down);
        step(Down);
        step(Enter);
        step(Down);
    }
    if (!receiver) {
        printf("Invite animation: %u bytes / 12 frames\n", animated);
        assert(animated > 0 && animated < 12 * 1024);
    }
    save("invite-21");
    mesh.endpoint = nullptr;
}
