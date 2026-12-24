#include "meshwork-fixtures.h"

namespace flipctl::meshwork
{
#if !defined(ARCH_ESP32)
GatewayKey testPeer{1, 2, 3};
GatewayKey peerKey(uint32_t node)
{
    return node == 11 ? testPeer : GatewayKey{};
}
#endif

const char *testView(unsigned index)
{
    struct Example {
        View view;
        const char *name;
    };
    static constexpr Example examples[] = {
        {View::Main, "work-main"},       {View::Nodes, "work-nodes"},
        {View::Pair, "work-pair"},       {View::List, "work-list"},
        {View::Compose, "work-compose"}, {View::Wait, "work-wait"},
        {View::Error, "work-error"},     {View::Detail, "work-detail"},
        {View::Review, "work-review"},   {View::Confirm, "work-confirm"},
        {View::Gateway, "work-gateway"}, {View::Reader, "work-reader"},
        {View::Result, "work-result"},   {View::Outbox, "work-outbox"},
#if M9_MW31
        {View::Paused, "work-paused"},   {View::Estimate, "work-estimate"},
#endif
    };
    if (index >= std::size(examples))
        return nullptr;
    c = Client{};
    c.own = 10;
    c.gateway = 11;
    c.pinned = c.selected = peerKey(c.gateway);
    c.task = 42;
    c.approval = 42;
    c.taskState = 2;
    c.op = examples[index].view == View::List ? Tasks : examples[index].view == View::Wait ? Read : History;
    c.session = {42, "Session", 2, "Project"};
    c.target = {99, "Gateway", 0, ""};
    c.rows = {{21, "Item Alpha", 2, "Project"}};
    c.drafts = {{99, "Draft text", 1, ""}};
    c.detail = "Question\nAnswer";
    c.body = "Review request\nPlease check";
    c.error = "Network trouble";
    c.started = c.lastSeen = ticks();
    c.online = c.tx = true;
    c.frame.size = wire::HEADER;
    c.frame.packetId = 123;
    c.frame.bytes[0] = 'M';
    c.frame.bytes[1] = 'W';
    c.frame.bytes[2] = wire::VERSION;
    c.frame.bytes[3] = c.op;
    for (unsigned i = 4; i < wire::PREFIX; ++i)
        c.frame.bytes[i] = i;
    write32(c.frame.bytes + wire::PREFIX, c.task);
    Pending pending{};
    pending.title = "Queued task";
    pending.frame.size = wire::HEADER + 5;
    pending.frame.bytes[0] = 'M';
    pending.frame.bytes[1] = 'W';
    pending.frame.bytes[2] = wire::VERSION;
    pending.frame.bytes[3] = Create;
    for (unsigned i = 4; i < wire::PREFIX; ++i)
        pending.frame.bytes[i] = i;
    write32(pending.frame.bytes + wire::PREFIX, 99);
    std::memcpy(pending.frame.bytes + wire::HEADER, "hello", 5);
    c.outbox.push_back(std::move(pending));
    show(examples[index].view);
    return examples[index].name;
}

void testClear()
{
    objects.clear();
    c = Client{};
    live = Client{};
    samples.clear();
    outbound = {};
}
} // namespace flipctl::meshwork
