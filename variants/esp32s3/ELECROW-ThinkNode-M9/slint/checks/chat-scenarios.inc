// Exercise the real chat screen against two conversations, a failed send and
// editable replies.
struct ChatScenarioMesh final : Mesh {
    NodeStore::Records peers;
    ChatHistory histories[2];
    Unread unread;
    geo::View camera;
    Panel current = Panel::Home;
    uint32_t selected = 0;
    bool visible = false, acceptSend = false;
    std::vector<std::string> replies{"OK"};

    ChatScenarioMesh()
    {
        for (uint32_t id : {11u, 12u}) {
            NodeRecord node{};
            node.id = id;
            std::snprintf(node.user.short_name, sizeof(node.user.short_name), "%s", id == 11 ? "BRDG" : "HILL");
            peers[id] = node;
        }
        histories[0].messages = {{"earlier", false, 11, LogMessage::eAcked, 0, 100},
                                 {"new A", false, 11, LogMessage::eAcked, 0, 101}};
        histories[1].messages = {{"new B", false, 12, LogMessage::eAcked, 0, 102}};
        unread.receive(11, 101);
        unread.receive(12, 102);
    }
    Status status() const override
    {
        return {"EU", "LongFast", "CLIENT", "80%", "M9", 10,   1700000000, unread.total(),
                50,   60,         10,       true,  true, true, false,      true};
    }
    Panel panel() const override { return current; }
    const NodeStore::Records &nodes() const override { return peers; }
    const char *channelName(uint32_t id) const override { return id == 0 ? "Channel" : nullptr; }
    ChannelKey channelKey(uint32_t) const override { return ChannelKey::Default; }
    uint32_t chatId() const override { return selected; }
    unsigned chatCount() const override { return 2; }
    uint32_t chatAt(unsigned i) const override { return i < 2 ? 11 + i : UINT32_MAX; }
    const ChatHistory *history(uint32_t id) const override { return id == 11 || id == 12 ? &histories[id - 11] : nullptr; }
    uint32_t chatUnread(uint32_t id) const override { return unread.count(id); }
    void chatVisibility(uint32_t id, bool value) override { visible = id == selected && value; }
    void chatSeen(uint32_t id, const ChatHistory &history) override
    {
        for (const auto &entry : history.messages)
            if (entry.packetId && entry.packetId == unread.lastPacket(id)) {
                unread.clear(id);
                return;
            }
    }
    const char *reply(unsigned i) const override { return i < replies.size() ? replies[i].c_str() : nullptr; }
    bool saveReply(unsigned i, const std::string &text) override
    {
        if (i > replies.size() || text.find('|') != std::string::npos)
            return false;
        if (i == replies.size())
            replies.push_back(text);
        else if (text.empty())
            replies.erase(replies.begin() + i);
        else
            replies[i] = text;
        return true;
    }
    size_t messageLimit(uint32_t) const override { return 8; }
    bool send(uint32_t, const std::string &) override { return acceptSend; }
    geo::View &mapView() override { return camera; }
    bool drawMap(MapPixels &, bool, carto::Roads *) override { return false; }
    bool act(Action action, uint32_t id) override
    {
        current = action == Action::Chat ? Panel::Chat : Panel::Home;
        if (action == Action::Chat)
            selected = id;
        return true;
    }
};

void checkChatScenarios()
{
    ChatScenarioMesh mesh;
    Screen screen(mesh);
    auto step = [&](uint32_t key = 0, bool held = false) {
        now += 50;
        assert(screen.tick({key, held}, true));
    };
    step();
    step(CHAT_KEY);
    assert(lastScreen == Page::Chats);
    now += 1500;
    assert(!screen.tick({}, false));
    mesh.histories[0].messages.push_back({"another A", false, 11, LogMessage::eAcked, 0, 99});
    mesh.unread.receive(11, 99);
    step();
    now += 200;
    assert(screen.tick({}, false));
    now += 3000;
    assert(screen.tick({}, false));
    now += 1500;
    assert(!screen.tick({}, false));
    step(Enter);
    assert(mesh.unread.count(11) == 0 && mesh.unread.count(12) == 1 && mesh.visible);
    step(Up);
    assert(!mesh.visible);
    mesh.histories[0].messages.push_back({"arrived while reading", false, 11, LogMessage::eAcked, 0, 103});
    mesh.unread.receive(11, 103);
    step();
    assert(mesh.unread.count(11) == 1 && !mesh.visible);
    step(Down);
    assert(mesh.unread.count(11) == 1);
    step(Down);
    assert(mesh.unread.count(11) == 0 && mesh.unread.count(12) == 1 && mesh.visible);

    std::string meta, body;
    screen.testMessage({"12:30\nEverything is fine", false, 11, LogMessage::eAcked, 1700000000, 104}, meta, body);
    assert(meta.find("BRDG") != std::string::npos && meta.find(':') != std::string::npos);
    assert(body == "12:30\nEverything is fine");

    step(REPLY_KEY);
    step(Right);
    step(Backspace);
    step(Backspace);
    step(Diacritic);
    step('q');
    step('w');
    step(Enter);
    assert(mesh.replies[0] == "йц");
    step(Escape);
    step('q');
    assert(mesh.editor.text == "й");
    step(Backspace);
    assert(mesh.editor.text.empty());

    mesh.histories[0].messages.push_back({"retry", true, 10, LogMessage::eFailed, 0, 105});
    step();
    step(Backspace, true);
    assert(mesh.editor.text == "retry");
    step(Enter);
    assert(mesh.editor.text == "retry");
    mesh.acceptSend = true;
    step(Enter);
    assert(mesh.editor.text.empty());
}
