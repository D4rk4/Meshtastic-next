#ifdef M9_SLINT
#include "MeshWork.h"
#include "FlipCtl.h"
#include "FlipCtlPaint.h"
#include "MeshWorkObjects.h"
#include "MeshWorkPager.h"
#include "MeshWorkProtocol.h"
#include "slint/ListFrame.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32) || defined(ARCH_ESP32)
#include <Preferences.h>
#include <esp_random.h>
#include <nvs.h>
#else
#include <random>
#endif

namespace flipctl::meshwork
{
namespace
{
constexpr size_t HEADER = wire::HEADER, MAX_TEXT = wire::BLOCK;
wire::Objects objects;
Frame outbound;
enum class View {
    Main,
    Nodes,
    Pair,
    List,
    Compose,
    Wait,
    Error,
    Detail,
    Review,
    Confirm,
    Gateway,
    Reader,
    Result,
    Outbox,
    Paused,
    Estimate
};
struct Retry {
    uint32_t gap = 3000;
    unsigned attempts = 0, misses = 0;
    bool measuring = false;

    void progress(uint32_t elapsed)
    {
        if (measuring)
            gap = (3 * gap + std::clamp<uint32_t>(elapsed, 1000, 15000)) / 4;
        measuring = true;
        misses = 0;
    }

    uint32_t delay(bool partial, bool tail) const
    {
        // A missing interior fragment may still be in the mesh retransmission queue.
        const uint32_t wait = !partial ? 45000 : tail ? std::max<uint32_t>(6000, 2 * gap) : std::max<uint32_t>(18000, 4 * gap);
        return std::min<uint32_t>(120000, wait << std::min(2U, misses));
    }
};
struct Item {
    uint32_t id;
    std::string name;
    uint8_t state = 0;
    std::string subtitle{};
};
constexpr const char *STATES[] = {"",       "Idle",    "Running",  "Error", "Accepted", "Review",
                                  "On Mac", "Unknown", "Rejected", "Done",  "Stopped"};
constexpr const char *MENUS[] = {"Approvals", "Tasks", "New task", "Projects", "Link and queue"};
constexpr Icon ICONS[] = {icons::Key, icons::Chat, icons::Tool, icons::Network, icons::Node};
struct Pending {
    Frame frame;
    std::string title;
    Frame sent{};
    uint32_t busyStarted = 0, busyDuration = 0;
    uint8_t busyOp = 0;
    bool fullRecovery = false;
    wire::Objects::Saved partial{nullptr, nullptr};
};
struct Client {
    Frame frame;
    Frame original;
    Retry retry;
    wire::Versions versions;
    std::array<uint8_t, 8> turnToken{};
    uint32_t turn = 0;
    unsigned turnIndex = 0;
    uint8_t turnPage = 0;
    bool turnMore = false;
    uint32_t own = 0, gateway = 0, started = 0, busyStarted = 0, busyDuration = 0, lastSentPacketId = 0;
    GatewayKey pinned{};
    uint32_t task = 0, approval = 0;
    View view = View::Main;
    Op op = Tasks;
    unsigned index = 0, line = 0;
    uint8_t page = 0, state = 0, lastSentOp = 0, busyOp = 0;
    bool queued = false, delivered = false, failed = false, more = false, yes = false;
    bool demo = false;
    bool object = false, cached = false, localError = false, busy = false, busyInvalid = false;
    bool initialized = false, russian = false, creating = false, haveStats = false, online = false, tx = false;
    uint8_t counts[4]{};
    uint32_t lastSeen = 0;
    uint32_t project = 0;
    std::string preset;
    Item session{};
    std::vector<Item> projects;
    std::vector<Pending> outbox;
    int sending = -1;
    Op listOp = Tasks;
    uint8_t listPage = 0;
    unsigned listIndex = 0;
    bool listMore = false;
    std::string detail;
    uint8_t taskState = 0;
    std::vector<Item> savedRows;
    GatewayKey selected{};
    std::vector<Item> rows, drafts;
    Item target{};
    std::string body, error, composer;
    TextPager pager;
} c;

uint32_t randomId()
{
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32) || defined(ARCH_ESP32)
    return esp_random() | 1U;
#else
    return std::random_device{}() | 1U;
#endif
}

std::string nodeId(uint32_t id)
{
    char text[12];
    snprintf(text, sizeof(text), "!%08x", static_cast<unsigned>(id));
    return text;
}

uint32_t read32(const uint8_t *p)
{
    return p[0] | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

void write32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++)
        p[i] = value >> (8 * i);
}

using wire::validText;

void show(View view)
{
    c.view = view;
    c.line = c.index = 0;
    c.yes = false;
    c.pager.reset();
}

void fail(const char *error)
{
    c.queued = false;
    c.busy = c.busyInvalid = false;
    show(View::Error);
    c.error = error;
    c.localError = true;
}

bool expired()
{
    return !c.busy && (c.failed || elapsed(c.started) >= c.retry.delay(c.object && objects.done(), objects.hasTail()));
}

uint32_t busyRemaining(uint32_t start, uint32_t duration)
{
    const uint32_t spent = elapsed(start);
    return spent >= duration ? 0 : (duration - spent + 999) / 1000;
}

uint32_t busyRemaining()
{
    return c.busy ? busyRemaining(c.busyStarted, c.busyDuration) : 0;
}

std::string retryIn(Language language, uint32_t seconds)
{
    return std::string(trStatic(language, "Retry in")) + " " + std::to_string(seconds) + " " + trStatic(language, "sec");
}

bool reloadTurns()
{
    return wire::EXTENDED && c.view == View::Error && !c.localError && c.op == Turn && c.task;
}

bool valid(const NodeRecord &node)
{
    return node.id >= 8 && node.id < UINT32_MAX - 1 && node.id != c.own && node.hasKey && !node.hasBadKey && !node.unmessagable &&
           node.user.publicKeySize == 32;
}

GatewayKey fingerprint(Mesh &mesh, uint32_t id)
{
    auto it = mesh.nodes().find(id);
    return it != mesh.nodes().end() && valid(it->second) ? peerKey(id) : GatewayKey{};
}

void choose(Mesh &mesh)
{
    show(View::Nodes);
    c.rows.clear();
    for (auto &[id, node] : mesh.nodes())
        if (valid(node))
            c.rows.push_back({id, node.user.long_name});
    std::sort(c.rows.begin(), c.rows.end(), [](auto &a, auto &b) { return a.id < b.id; });
}

std::string &draft()
{
    for (auto &item : c.drafts)
        if (item.id == c.target.id && item.state == uint8_t(c.task != 0))
            return item.name;
    if (c.drafts.size() == 8)
        c.drafts.erase(c.drafts.begin());
    c.drafts.push_back({c.target.id, {}, uint8_t(c.task != 0)});
    return c.drafts.back().name;
}

bool connected()
{
    return c.online && (c.demo || elapsed(c.lastSeen) < 120000);
}

const char *profile()
{
    return wire::DRE && objects.dreAvailable() ? "MW3.2" : wire::EXTENDED ? "MW3.1" : "MW3";
}

void previewRequest();

bool canSend(Mesh &mesh)
{
    const auto status = mesh.status();
    return status.tx && !status.locked && status.own == c.own && c.pinned != GatewayKey{} &&
           fingerprint(mesh, c.gateway) == c.pinned;
}

uint32_t nextPacketId()
{
    auto packetId = randomId();
    while (packetId == c.frame.packetId || packetId == c.lastSentPacketId)
        packetId += 2;
    return packetId;
}

void queueFrame()
{
    const auto packetId = nextPacketId();
    outbound.packetId = c.frame.packetId = packetId;
    if (c.sending >= 0 && size_t(c.sending) < c.outbox.size())
        c.outbox[c.sending].frame.packetId = packetId;
    outbound.destination = c.gateway;
    c.started = ticks();
    c.delivered = c.failed = false;
    c.queued = true;
    show(View::Wait);
}

bool selectBusyRetry()
{
    if (c.busyInvalid && c.object) {
        if (!objects.begin(c.frame, outbound, &c.original))
            return false;
    } else if (c.object && (c.busyOp == 31 || c.busyOp == 32) && objects.resume(outbound))
        return true;
    if (c.object && c.busyOp == 30)
        return objects.resume(outbound, true);
    outbound = c.original;
    return true;
}

void transmit(Mesh &mesh)
{
    if (c.demo)
        return previewRequest();
    if (!canSend(mesh))
        return fail("Check TX and gateway key");
    c.busy = c.busyInvalid = false;
    c.frame.destination = c.gateway;
    c.retry = {};
    Pending *pending = c.sending >= 0 && size_t(c.sending) < c.outbox.size() ? &c.outbox[c.sending] : nullptr;
    Frame *sent = pending ? &pending->sent : nullptr;
    const bool retry = sent && sent->size;
    const bool resumingBusy = pending && pending->busyDuration && retry;
    const bool waiting = resumingBusy && elapsed(pending->busyStarted) < pending->busyDuration;
    if (resumingBusy)
        c.busyOp = pending->busyOp;
    c.object = wire::isObject(c.op);
    if (c.object) {
        if (retry && objects.activeRequest(*sent)) {
            outbound = *sent;
        } else {
            // A queued reply can outlive the foreground transfer and its BUSY deadline.
            for (auto &other : c.outbox)
                if (&other != pending && other.sent.size && objects.activeRequest(other.sent) && !objects.save(other.partial))
                    return fail("MW3 buffer unavailable");
            if (!objects.begin(c.frame, outbound, retry ? sent : nullptr))
                return fail("MW3 buffer unavailable");
            if (retry)
                objects.restore(pending->partial);
        }
    } else if (!wire::encodeControl(c.frame, outbound))
        return fail("Invalid MW3 request");
    c.original = outbound;
    // Preserve the request ID and the original base hint across retries.
    if (sent && !retry)
        *sent = outbound;
    if (waiting) {
        c.busy = c.delivered = true;
        c.busyStarted = pending->busyStarted;
        c.busyDuration = pending->busyDuration;
        c.queued = c.failed = false;
        return show(View::Wait);
    }
    if (resumingBusy) {
        if (!selectBusyRetry())
            return fail("Invalid MW3 request");
    } else if (retry && pending->fullRecovery) {
        // A paused FULL has no bytes to park until the first fragment arrives.
        if (!objects.resume(outbound, !objects.fullRequested()))
            return fail("Invalid MW3 request");
    }
    if (pending)
        pending->busyDuration = 0;
    queueFrame();
}

void retryRequest(Mesh &mesh, bool automatic)
{
    if (c.busy && busyRemaining())
        return;
    if (!canSend(mesh))
        return fail("Check TX and gateway key");
    if (c.busy) {
        if (!selectBusyRetry())
            return fail("Invalid MW3 request");
        c.busy = c.busyInvalid = false;
        if (c.sending >= 0 && size_t(c.sending) < c.outbox.size())
            c.outbox[c.sending].busyDuration = 0;
        return queueFrame();
    }
    if (c.object ? !objects.resume(outbound) : !wire::encodeControl(c.frame, outbound))
        return fail("Invalid MW3 request");
    if (!automatic)
        c.retry = {};
    else {
        ++c.retry.attempts;
        ++c.retry.misses;
        c.retry.measuring = false;
    }
    queueFrame();
}

void pauseTransfer(Mesh &mesh)
{
    const bool dispatched = !c.queued || c.retry.attempts || objects.done();
    c.queued = false;
    if (dispatched && canSend(mesh)) {
        outbound = c.frame;
        outbound.packetId = nextPacketId();
        outbound.bytes[3] = 33;
        outbound.size = wire::PREFIX;
        c.queued = true;
    }
    show(View::Paused);
}

void abandon(Mesh &mesh)
{
    if (wire::EXTENDED && c.object)
        pauseTransfer(mesh);
    else
        c.queued = false;
    c.busy = c.busyInvalid = false;
}

const wire::Hint &estimate()
{
    return c.op == History ? c.versions.history : c.versions.report;
}

void request(Mesh &mesh, Op op, uint32_t id = 0, uint8_t page = 0, const std::string &text = {}, bool refresh = false)
{
    if (text.size() > MAX_TEXT)
        return fail("Prompt too long");
    if (op == Read && wire::EXTENDED && !c.demo)
        op = ReadPlus;
    if (op == Read || op == ReadPlus || op == Create || op == Reply || op == Approval)
        c.versions = {};
    c.busy = c.busyInvalid = false;
    c.op = op;
    c.cached = c.object = false;
    c.queued = false;
    if (!c.demo && !refresh && !page && (op == History || op == Report) && c.pinned != GatewayKey{} &&
        c.pinned == fingerprint(mesh, c.gateway) && objects.cached(op, id, c.body)) {
        c.cached = c.object = true;
        c.more = false;
        c.page = 0;
        show(op == Report ? View::Result : View::Reader);
        return;
    }
    if (!refresh && (op == History || op == Report) && estimate().bytes > 150)
        return show(View::Estimate);
    c.frame = {};
    auto p = c.frame.bytes;
    p[0] = 'M';
    p[1] = 'W';
    p[2] = wire::VERSION;
    p[3] = op;
    write32(p + 4, randomId());
    write32(p + 8, randomId());
    write32(p + 12, id);
    p[16] = page;
    memcpy(p + HEADER, text.data(), text.size());
    c.frame.size = HEADER + text.size();
    if (op == Turn) {
        write32(p + HEADER, c.turn);
        memcpy(p + HEADER + 4, c.turnToken.data(), c.turnToken.size());
        c.frame.size = HEADER + 12;
    }
    c.sending = -1;
    if (op == Create || op == Reply) {
        if (c.outbox.size() >= 5)
            return fail("Queue full. Open Link and queue.");
        c.sending = c.outbox.size();
        c.outbox.push_back({c.frame, c.target.name});
        draft().clear();
        if ((!c.demo && !mesh.status().tx) || !connected()) {
            show(View::Outbox);
            return;
        }
    }
    transmit(mesh);
}

void selectTask()
{
    show(View::Detail);
    c.body.clear();
    c.state = c.taskState;
    c.page = 0;
    c.more = false;
}

void returnToTurns()
{
    show(View::List);
    c.op = Turns;
    c.page = c.turnPage;
    c.more = c.turnMore;
    c.index = c.turnIndex;
}

void restoreList()
{
    if (c.savedRows.empty())
        return show(View::Main);
    show(View::List);
    c.rows = c.savedRows;
    c.op = c.listOp;
    c.page = c.listPage;
    c.index = c.listIndex;
    c.more = c.listMore;
}

void compose(const Item &item, bool reply)
{
    c.target = item;
    if (!reply)
        c.task = 0;
    show(View::Compose);
    draft();
}

void newTask(Mesh &mesh)
{
    c.creating = true;
    if (!c.projects.empty())
        compose(c.projects.front(), false);
    else
        request(mesh, Spaces);
}

// The preview owns a separate model. It must never enter the transport or persist a gateway.
Client live;
struct Sample {
    uint32_t id, project;
    uint8_t state;
    std::string title, prompt, answer;
};
std::vector<Sample> samples;
constexpr const char *PROJECTS[] = {"Meshwork", "M9 UI", "Field network", "Notes"};

void previewStats()
{
    c.haveStats = true;
    c.counts[0] = c.counts[1] = 0;
    for (const auto &item : samples) {
        c.counts[0] += item.state == 5;
        c.counts[1] += item.state == 2;
    }
    c.counts[2] = samples.size();
    c.counts[3] = 4;
}

void previewStart()
{
    live = std::move(c);
    c = Client{};
    c.demo = true;
    c.tx = c.online = true;
    c.gateway = 11;
    c.preset = "LongFast";
    samples = {
        {42, 1, 5, "Retry after disconnect", "Check retries after a disconnect.",
         "I need to read the queue code to check for duplicate starts."},
        {41, 2, 2, "Cyrillic menu", "Check the M9 labels.", "Testing line breaks and font fallback."},
        {40, 1, 9, "Gateway tests", "Run the gateway tests.", "All 18 tests passed. No missing fragments or repeated commands."},
        {39, 3, 9, "Node report", "Summarize the field network.", "Four nodes heard within the last hour."},
        {38, 4, 9, "Field notes", "Review my notes.", "Three entries are ready."}};
    previewStats();
}

void previewRequest()
{
    auto id = read32(c.frame.bytes + 12);
    c.page = c.frame.bytes[16];
    c.more = false;
    if (!c.online)
        return fail("Demo offline. Reconnect in Link and queue.");
    if (c.op == Overview) {
        previewStats();
        return show(View::Main);
    }
    if (c.op == Spaces) {
        c.projects.clear();
        constexpr const char *hosts[] = {"Code / Mac", "Code / Mac", "Code / SSH", "Cowork / Mac"};
        for (unsigned i = 0; i < 4; i++)
            c.projects.push_back({i + 1, PROJECTS[i], 0, hosts[i]});
        c.rows = c.projects;
        if (c.creating) {
            c.creating = false;
            return compose(c.rows.front(), false);
        }
        return show(View::List);
    }
    if (c.op == Tasks || c.op == Approvals) {
        c.rows.clear();
        int skip = c.page * 4;
        for (auto &s : samples) {
            if ((c.op == Approvals && s.state != 5) || (c.op == Tasks && id && s.project != id))
                continue;
            if (skip-- > 0)
                continue;
            if (c.rows.size() == 4) {
                c.more = true;
                break;
            }
            c.rows.push_back({s.id, s.title, s.state, "#" + std::to_string(s.id) + " / " + PROJECTS[s.project - 1]});
        }
        return show(View::List);
    }
    if (c.op == Turns) {
        c.rows = {{1, "Demo turn", c.taskState}};
        return show(View::List);
    }
    if (c.op == Turn) {
        c.body = c.detail;
        return show(View::Reader);
    }
    if (c.op == Create || c.op == Reply) {
        std::string text(reinterpret_cast<const char *>(c.frame.bytes + HEADER), c.frame.size - HEADER);
        if (c.op == Create) {
            if (samples.size() >= 12)
                samples.pop_back();
            samples.insert(samples.begin(), Sample{samples.front().id + 1, id, 2, "New task", text,
                                                   "Demo task accepted. Refresh for the result."});
            id = samples.front().id;
            c.savedRows.clear();
        }
        c.outbox.erase(c.outbox.begin() + c.sending);
        c.sending = -1;
    }
    for (auto &s : samples) {
        if (s.id != id)
            continue;
        c.task = s.id;
        c.session = {s.id, s.title, s.state, "#" + std::to_string(s.id) + " / " + PROJECTS[s.project - 1]};
        if (c.op == Approval && s.state == 5) {
            c.approval = id;
            c.body = "Allow MeshWork to read this file once?\n/demo/meshwork/gateway/queue.go";
            return show(View::Review);
        }
        if (c.op == History || c.op == Activity || c.op == Report) {
            if (c.op == History)
                c.body = "YOU\n" + s.prompt + "\n\nASSISTANT\n" + s.answer;
            if (c.op == Activity)
                c.body = std::string("Queued on M9\nRadio delivery confirmed\nGateway accepted task\n") + STATES[s.state];
            if (c.op == Report) {
                c.body = c.page ? "Full demo result\n" + s.answer + "\nNo further activity." : s.answer;
                c.more = !c.page;
            }
            return show(c.op == Report ? View::Result : View::Reader);
        }
        if (c.op == Deny || c.op == Stop) {
            s.state = 10;
            s.answer = c.op == Stop ? "Task stopped." : "Permission denied. File was not read.";
        } else if (c.op == Allow || (c.op == Read && s.state == 2 && s.id > 42)) {
            s.state = 9;
            s.answer = c.op == Allow ? "Found a duplicate start after reconnect." : "Demo complete. No commands were sent.";
        } else if (c.op == Reply) {
            s.state = 9;
            s.prompt.assign(reinterpret_cast<const char *>(c.frame.bytes + HEADER), c.frame.size - HEADER);
            s.answer = "Reply received in demo mode.";
        }
        c.taskState = s.state;
        c.detail = s.prompt + "\n" + s.answer;
        previewStats();
        for (auto &item : c.savedRows)
            if (item.id == s.id)
                item.state = s.state;
        if (c.listOp == Approvals && s.state != 5)
            c.savedRows.clear();
        return selectTask();
    }
    fail("Open the task list again.");
}

void move(uint32_t code, unsigned count)
{
    if (!count)
        return;
    if (code == Up)
        c.index = (c.index + count - 1) % count;
    if (code == Down)
        c.index = (c.index + 1) % count;
}

std::string_view visible(std::string_view text, int height, unsigned page, bool &next)
{
    if (text.data() == c.body.data() && text.size() == c.body.size()) {
        const auto result = c.pager.page(text, 296, height, page);
        next = result.more;
        return result.text;
    }
    size_t off = 0, len = 0;
    do {
        off += len;
        len = wrappedPrefix(text.substr(off), 296, height);
    } while (page-- && len && off + len < text.size());
    next = off + len < text.size();
    return text.substr(off, len);
}

void paragraph(slint::ListFrame &p, const std::string &text, int height)
{
    bool more = false;
    const auto part = visible(text, height, c.line, more);
    p.text(12, 44, 296, part, 14, INK, Align::Start, height);
    if (more)
        p.right(310, 44 + height, 96, trStatic(p.language, "Right >"));
}

void chooseButton(slint::ListFrame &p, const char *no, const char *yes)
{
    for (int i = 0; i < 2; ++i) {
        const bool selected = c.yes == bool(i);
        p.box(9 + i * 154, 170, 148, 34, selected ? INK : SHADE, 5, selected);
        p.text(12 + i * 154, 178, 142, trStatic(p.language, i ? yes : no), 16, INK, Align::Center);
    }
    p.footer("Back", "Left", "Right", "Confirm");
}

std::string count(unsigned i)
{
    return c.haveStats ? std::to_string(c.counts[i]) : "-";
}

void list(slint::ListFrame &p)
{
    const bool nodes = c.view == View::Nodes;
    p.title(trStatic(p.language, nodes               ? "Select gateway"
                                 : c.op == Spaces    ? "Projects"
                                 : c.op == Turns     ? "Turns"
                                 : c.op == Approvals ? "Approvals"
                                                     : "Tasks"),
            nodes ? "PKI" : std::string(trStatic(p.language, "Page")) + " " + std::to_string(c.page + 1));
    if (c.rows.empty())
        paragraph(p,
                  trStatic(p.language, nodes               ? "No PKI peers. Exchange node information with the Mac radio first."
                                       : c.op == Approvals ? "No pending approvals."
                                                           : "Nothing here yet."),
                  120);
    const unsigned start = c.index / 4 * 4;
    for (unsigned i = start; i < c.rows.size() && i < start + 4; ++i) {
        const auto &r = c.rows[i];
        p.row(37 + 45 * (i - start), 45, i == c.index,
              nodes            ? Icon{icons::Node}
              : c.op == Spaces ? Icon{icons::Network}
              : r.state == 5   ? Icon{icons::Key}
                               : Icon{icons::Chat},
              r.name, nodes ? nodeId(r.id) : trStatic(p.language, STATES[r.state]), r.subtitle);
    }
    p.footer("Back", !nodes && c.page ? "< Prev" : "Up",
             !nodes && c.more         ? "Next >"
             : nodes || c.op == Turns ? "Down"
                                      : "N New",
             "Open");
}

std::string typed(uint32_t code)
{
    return typedKey(code, c.russian);
}

bool edit(Mesh &mesh, uint32_t code)
{
    auto &text = draft();
    if (code == Enter) {
        if (text.find_first_not_of(' ') != std::string::npos)
            request(mesh, c.task ? Reply : Create, c.target.id, 0, text);
    } else if (code == Diacritic || code == Up)
        c.russian = !c.russian;
    else if (!c.task && !c.projects.empty() && (code == Left || code == Right)) {
        auto it = std::find_if(c.projects.begin(), c.projects.end(), [](auto &i) { return i.id == c.target.id; });
        const auto n = c.projects.size();
        compose(c.projects[(it - c.projects.begin() + (code == Left ? n - 1 : 1)) % n], false);
    } else if (code == Backspace && !text.empty()) {
        size_t pos = text.size() - 1;
        while (pos && (uint8_t(text[pos]) & 192) == 128)
            --pos;
        text.resize(pos);
    } else if (code >= 32 && code < 127) {
        auto glyph = typed(code);
        if (text.size() + glyph.size() <= MAX_TEXT)
            text += glyph;
    }
    return true;
}

void taskButtons(slint::ListFrame &p)
{
    const bool active = c.taskState == 2 || c.taskState == 4 || c.taskState == 5;
    const char *names[] = {c.taskState == 5   ? "Review"
                           : c.taskState == 9 ? "Result"
                                              : "Refresh",
                           "Activity", active ? "Stop" : "Reply"};
    for (unsigned i = 0; i < 3; i++) {
        p.box(5 + i * 104, 180, 102, 31, i == c.index ? INK : SHADE, 5, i == c.index);
        p.text(7 + i * 104, 187, 98, trStatic(p.language, names[i]), 14, INK, Align::Center);
    }
    p.footer("Back", "Up Log", "Dn Sync", "Select");
}

void detail(slint::ListFrame &p)
{
    p.title(c.session.subtitle.empty() ? trStatic(p.language, "Task") : c.session.subtitle,
            trStatic(p.language, STATES[c.taskState]));
    p.text(10, 39, 300, c.session.name, 14);
    const std::string_view content = c.detail;
    const auto sep = content.find('\n');
    const auto prompt = sep == std::string_view::npos ? std::string_view(c.session.name) : content.substr(0, sep);
    const auto answer = sep == std::string_view::npos ? content : content.substr(sep + 1);
    p.box(6, 59, 308, 52, INK, 5);
    p.text(13, 61, 290, trStatic(p.language, "YOU"), 12, AMBER);
    p.text(13, 75, 292, prompt.substr(0, wrappedPrefix(prompt, 292, 35)), 14, AMBER, Align::Start, 35);
    p.text(10, 113, 180, "MESHWORK", 12, MUTED);
    if (wire::EXTENDED)
        p.right(308, 113, 110, std::string("T ") + trStatic(p.language, "Turns"));
    p.text(10, 127, 300, answer.substr(0, wrappedPrefix(answer, 300, 52)), 14, INK, Align::Start, 52);
    taskButtons(p);
}
} // namespace

void poll(Mesh &mesh)
{
    if (c.demo || c.view != View::Wait || c.queued)
        return;
    if (c.busy) {
        if (!busyRemaining())
            retryRequest(mesh, true);
        return;
    }
    if (c.retry.attempts >= 8 || c.retry.misses >= 3)
        return;
    if (elapsed(c.started) >= c.retry.delay(c.object && objects.done(), objects.hasTail()))
        retryRequest(mesh, true);
}

void closeDemo()
{
    if (!c.demo)
        return;
    samples.clear();
    c = std::move(live);
}

void leave(Mesh &mesh)
{
    closeDemo();
    if (c.view == View::Wait) {
        abandon(mesh);
        show(View::Main);
    } else if (c.view == View::Paused) {
        c.busy = c.busyInvalid = false;
        show(View::Main);
    }
}

const GatewayKey &pairedKey()
{
    return c.pinned;
}

const Frame *take()
{
    if (c.demo || !c.queued)
        return nullptr;
    c.queued = false;
    if (!c.gateway || c.gateway != outbound.destination || c.pinned == GatewayKey{} || peerKey(c.gateway) != c.pinned) {
        objects.clear();
        fail("Check gateway key");
        return nullptr;
    }
    c.lastSentOp = outbound.bytes[3];
    c.lastSentPacketId = outbound.packetId;
    return &outbound;
}

void delivery(uint32_t from, uint32_t id, bool failed)
{
    if (c.demo || c.busy || c.view != View::Wait || !id || id != c.frame.packetId || (from != c.gateway && from != c.own))
        return;
    if (failed) {
        c.failed = true;
        c.online = false;
    } else if (from == c.gateway)
        c.delivered = true;
}

static void receiveObject(const uint8_t *packet, size_t size)
{
    const auto progress = objects.append(packet, size);
    if (progress == wire::Progress::Ignore)
        return;
    if (progress == wire::Progress::Advanced) {
        c.retry.progress(elapsed(c.started));
        c.started = ticks();
        c.delivered = true;
        c.failed = false;
        return;
    }
    if (progress != wire::Progress::Complete || !objects.state() || objects.state() >= std::size(STATES) ||
        !validText(objects.data(), objects.size())) {
        const bool dreFailure = objects.dreRecovery();
        if (dreFailure && c.sending >= 0 && size_t(c.sending) < c.outbox.size())
            c.outbox[c.sending].fullRecovery = true;
        if (c.busy) {
            c.busyInvalid = dreFailure || (objects.parts() && objects.done() == objects.parts());
            if (dreFailure) {
                c.busyOp = 30;
                if (c.sending >= 0 && size_t(c.sending) < c.outbox.size())
                    c.outbox[c.sending].busyOp = c.busyOp;
            }
            return;
        }
        if (objects.repair(outbound, false)) {
            c.retry.measuring = false;
            ++c.retry.attempts;
            return queueFrame();
        }
        return fail("Invalid MW3 result");
    }
    const auto id = objects.task();
    const auto state = objects.state();
    const bool command = c.op == Create || c.op == Reply;
    if (command && (c.sending < 0 || size_t(c.sending) >= c.outbox.size()))
        return;
    objects.accept();
    c.busy = c.busyInvalid = false;
    c.lastSeen = ticks();
    c.online = true;
    c.queued = c.more = c.cached = false;
    c.page = 0;
    c.state = state;
    c.body.assign(reinterpret_cast<const char *>(objects.data()), objects.size());
    if (!command) {
        if (c.op == History)
            c.versions.history = {};
        if (c.op == Report)
            c.versions.report = {};
        show(c.op == Report ? View::Result : View::Reader);
        return;
    }
    if (c.op == Create) {
        c.session = {id, c.outbox[c.sending].title};
        c.savedRows.clear();
    }
    c.outbox.erase(c.outbox.begin() + c.sending);
    c.sending = -1;
    c.versions = {};
    c.haveStats = false;
    c.task = id;
    c.taskState = state;
    for (auto &item : c.savedRows)
        if (item.id == id)
            item.state = state;
    c.detail.assign(reinterpret_cast<const char *>(c.frame.bytes + HEADER), c.frame.size - HEADER);
    c.detail += '\n';
    size_t preview = std::min(c.body.size(), MAX_TEXT);
    while (preview && preview < c.body.size() && (uint8_t(c.body[preview]) & 192) == 128)
        --preview;
    c.detail.append(c.body, 0, preview);
    if (state == 9 && !c.body.empty()) {
        c.op = Report;
        show(View::Result);
    } else
        selectTask();
}

void receive(uint32_t from, uint32_t to, bool encrypted, const uint8_t *key, size_t keySize, const uint8_t *packet,
             size_t wireSize)
{
    if (c.demo || c.view != View::Wait || !encrypted || !c.gateway || from != c.gateway || to != c.own || !packet ||
        wireSize > wire::MAX_PACKET || !key || keySize != c.pinned.size() || c.pinned == GatewayKey{} ||
        memcmp(c.pinned.data(), key, keySize) || peerKey(c.gateway) != c.pinned)
        return;
    if (!wire::validPrefix(packet, wireSize) || memcmp(packet + 4, c.frame.bytes + 4, 8))
        return;
    if (packet[3] == 0xfe) {
        uint16_t seconds = 0;
        if (!wire::decodeBusy(c.frame, packet, wireSize, seconds))
            return;
        if (!c.busy)
            c.busyOp = c.lastSentOp;
        c.busy = true;
        c.busyStarted = ticks();
        c.busyDuration = uint32_t(seconds) * 1000;
        if (c.sending >= 0 && size_t(c.sending) < c.outbox.size()) {
            c.outbox[c.sending].busyStarted = c.busyStarted;
            c.outbox[c.sending].busyDuration = c.busyDuration;
            c.outbox[c.sending].busyOp = c.busyOp;
        }
        c.queued = c.failed = false;
        c.delivered = c.online = true;
        c.lastSeen = c.busyStarted;
        c.retry.measuring = false;
        return;
    }
    if (packet[3] == wire::ERROR_REPLY) {
        if (wireSize > wire::PREFIX && validText(packet + wire::PREFIX, wireSize - wire::PREFIX)) {
            c.queued = c.busy = c.busyInvalid = false;
            c.error.assign(reinterpret_cast<const char *>(packet + wire::PREFIX), wireSize - wire::PREFIX);
            c.localError = false;
            show(View::Error);
        }
        return;
    }
    if (c.object)
        return receiveObject(packet, wireSize);
    wire::Control response;
    if (!wire::decodeControl(c.frame, packet, wireSize, response))
        return;
    auto id = response.id;
    auto state = response.state;
    auto data = response.data;
    auto length = response.size;
    if (c.op == Overview) {
        memcpy(c.counts, data, 4);
        c.haveStats = true;
        show(View::Main);
    } else if (wire::isList(c.op)) {
        std::vector<Item> items;
        while (length) {
            if (length < 6 || !read32(data) || data[4] >= std::size(STATES) || !data[5] || data[5] > 37 || data[5] > length - 6 ||
                items.size() >= 4 || !validText(data + 6, data[5]))
                return;
            std::string label(reinterpret_cast<const char *>(data + 6), data[5]);
            auto sep = label.find('\n');
            items.push_back({read32(data), label.substr(0, sep), data[4], sep == std::string::npos ? "" : label.substr(sep + 1)});
            length -= 6 + data[5];
            data += 6 + data[5];
        }
        c.rows = std::move(items);
        if (c.op == Turns)
            c.turnToken = response.turnToken;
        if (c.op == Spaces)
            c.projects = c.rows;
        if (c.op == Spaces && c.creating && !c.rows.empty())
            compose(c.rows.front(), false);
        else
            show(View::List);
        c.creating = false;
    } else {
        if (!validText(data, length) || (c.op != Approval && id != c.task))
            return;
        if (c.op == Approval) {
            c.body.assign(reinterpret_cast<const char *>(data), length);
            c.approval = id;
            show(View::Review);
        } else {
            if (c.op != Read && c.op != ReadPlus)
                c.haveStats = false;
            for (auto &item : c.savedRows)
                if (item.id == id)
                    item.state = state;
            if (c.listOp == Approvals && state != 5)
                c.savedRows.clear();
            c.versions = response.versions;
            if (c.op == ReadPlus && state == 9)
                objects.refresh(id, c.versions);
            else if (c.op != Read || state != 9)
                objects.invalidate(id);
            c.taskState = state;
            c.detail.assign(reinterpret_cast<const char *>(data), length);
            selectTask();
        }
    }
    c.queued = c.busy = c.busyInvalid = false;
    c.lastSeen = ticks();
    c.online = true;
    c.state = state;
    c.page = response.page;
    c.more = response.more;
}

struct Pairing {
    uint32_t id;
    GatewayKey key;
};

void open(Mesh &mesh)
{
    closeDemo();
    if (c.own && c.own != mesh.status().own) {
        objects.clear();
        c = Client{};
    }
    c.own = mesh.status().own;
    c.tx = mesh.status().tx;
    c.preset = mesh.status().preset ? mesh.status().preset : "LoRa";
    if (!c.initialized) {
        c.initialized = true;
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32) || defined(ARCH_ESP32)
        // A new M9 has no MeshWork namespace. Read without creating one on first launch.
        nvs_handle_t handle;
        Pairing saved{};
        size_t length = sizeof(saved);
        auto result = nvs_open("meshwork", NVS_READONLY, &handle);
        if (result == ESP_OK) {
            result = nvs_get_blob(handle, "peer", &saved, &length);
            nvs_close(handle);
        }
        if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
            c.initialized = false;
            return fail("Cannot read gateway");
        }
        if (result == ESP_OK && length == sizeof(saved) && saved.key != GatewayKey{}) {
            c.gateway = saved.id;
            c.pinned = saved.key;
        }
#endif
    }
    if (c.gateway && c.pinned != fingerprint(mesh, c.gateway)) {
        objects.clear();
        if (c.view == View::Wait) {
            c.queued = false;
            return fail("Check gateway key");
        }
    } else if (c.gateway && c.pinned != GatewayKey{})
        objects.openDre(c.own, c.gateway, c.pinned.data());
    if (c.view != View::Wait)
        show(View::Main);
}

const char *summary()
{
    if (c.demo)
        return "Demo";
    if (c.view == View::Wait)
        return c.busy ? "Busy" : expired() ? "Check link" : c.delivered ? "Delivered" : "Sending";
    if (c.view == View::Review)
        return "Review";
    if (!c.outbox.empty())
        return "Queued";
    if (c.haveStats && c.counts[0])
        return "Review";
    return connected() ? "Mac online" : c.gateway ? "Direct" : "Setup";
}

bool key(Mesh &mesh, uint32_t code)
{
    const bool enter = code == Enter, left = code == Left, right = code == Right;
    if (!c.demo)
        c.tx = mesh.status().tx;
    if (code == Escape) {
        if (c.view == View::Wait)
            abandon(mesh);
        else if (c.view == View::Paused)
            c.busy = c.busyInvalid = false;
        if (c.view == View::Main) {
            if (!c.demo)
                return false;
            closeDemo();
            return true;
        }
        if (c.op == Turn && (c.view == View::Reader || c.view == View::Paused || c.view == View::Wait))
            returnToTurns();
        else if (reloadTurns() || c.view == View::Confirm || c.view == View::Review || c.view == View::Reader ||
                 c.view == View::Result || c.view == View::Estimate || (c.view == View::List && c.op == Turns) ||
                 ((c.view == View::Paused || c.view == View::Wait) && (c.op == History || c.op == Report || c.op == Activity)) ||
                 (c.view == View::Compose && c.task))
            selectTask();
        else if (c.view == View::Detail)
            restoreList();
        else if (c.view == View::Pair)
            choose(mesh);
        else if (c.view == View::Outbox || c.view == View::Nodes)
            show(View::Gateway);
        else
            show(View::Main);
        return true;
    }
    switch (c.view) {
    case View::Main:
        if (code == 'D' || code == 'd') {
            if (c.demo)
                closeDemo();
            else
                previewStart();
            break;
        }
        move(code, 5);
        if (enter || left || right || code == 'n' || code == 'N') {
            if (!c.gateway)
                choose(mesh);
            else if (right || code == 'n' || code == 'N')
                newTask(mesh);
            else if (left || c.index == 3) {
                c.creating = false;
                request(mesh, Spaces);
            } else if (c.index == 4) {
                if (!c.demo && wire::DRE && !objects.dreAvailable() && c.own == mesh.status().own && c.pinned != GatewayKey{} &&
                    fingerprint(mesh, c.gateway) == c.pinned)
                    objects.retryDre(c.own, c.gateway, c.pinned.data());
                show(View::Gateway);
            } else if (c.index == 2)
                newTask(mesh);
            else {
                c.project = 0;
                request(mesh, c.index == 0 ? Approvals : Tasks);
            }
        }
        break;
    case View::Gateway:
        move(code, 3);
        if (enter) {
            if (c.index == 0)
                request(mesh, Overview);
            else if (c.index == 1)
                show(View::Outbox);
            else if (c.demo)
                c.online = !c.online;
            else if (!c.outbox.empty())
                fail("Clear the queue before changing gateway.");
            else
                choose(mesh);
        }
        break;
    case View::Outbox:
        move(code, c.outbox.size());
        if (!c.outbox.empty()) {
            if (enter) {
                c.sending = c.index;
                c.frame = c.outbox[c.index].frame;
                c.op = Op(c.frame.bytes[3]);
                if (c.op == Reply)
                    c.task = read32(c.frame.bytes + 12);
                c.session = {c.task, c.outbox[c.index].title};
                transmit(mesh);
            } else if (code == Backspace) {
                c.outbox.erase(c.outbox.begin() + c.index);
                c.index = 0;
            }
        }
        break;
    case View::Nodes:
        move(code, c.rows.size());
        if (enter && !c.rows.empty()) {
            c.target = c.rows[c.index];
            c.selected = fingerprint(mesh, c.target.id);
            show(View::Pair);
        }
        break;
    case View::Pair:
        if (left || right)
            c.yes = right;
        if (enter && c.yes) {
            const Pairing pair{c.target.id, fingerprint(mesh, c.target.id)};
            if (pair.key == GatewayKey{} || pair.key != c.selected) {
                fail("Node key unavailable");
                break;
            }
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32) || defined(ARCH_ESP32)
            Preferences prefs;
            if (!prefs.begin("meshwork", false) || prefs.putBytes("peer", &pair, sizeof(pair)) != sizeof(pair)) {
                fail("Cannot save gateway");
                break;
            }
            prefs.end();
#endif
            objects.clear();
            c = Client{};
            c.own = mesh.status().own;
            c.tx = mesh.status().tx;
            c.preset = mesh.status().preset ? mesh.status().preset : "LoRa";
            c.initialized = true;
            c.gateway = pair.id;
            c.pinned = pair.key;
            objects.openDre(c.own, c.gateway, c.pinned.data());
            request(mesh, Overview);
        } else if (enter)
            choose(mesh);
        break;
    case View::Estimate:
        if (enter)
            request(mesh, c.op, c.task, 0, {}, true);
        break;
    case View::Paused:
        if (enter)
            retryRequest(mesh, false);
        break;
    case View::Wait:
        if (wire::EXTENDED && c.object && (code == 'p' || code == 'P'))
            pauseTransfer(mesh);
        else if (enter && expired())
            retryRequest(mesh, false);
        break;
    case View::Error:
        if (reloadTurns() && (enter || code == 'r' || code == 'R'))
            request(mesh, Turns, c.task);
        else if (enter)
            show(View::Main);
        break;
    case View::List: {
        const uint32_t parent = c.op == Tasks ? c.project : c.op == Turns ? c.task : 0;
        move(code, c.rows.size());
        if (right && c.more && c.page < 255)
            request(mesh, c.op, parent, c.page + 1);
        else if (left && c.page)
            request(mesh, c.op, parent, c.page - 1);
        else if (c.op == Turns && (code == 'r' || code == 'R'))
            request(mesh, Turns, c.task);
        else if (c.op != Turns && (code == 'n' || code == 'N')) {
            if (c.op == Spaces && !c.rows.empty())
                compose(c.rows[c.index], false);
            else
                newTask(mesh);
        } else if (enter && !c.rows.empty()) {
            c.target = c.rows[c.index];
            if (c.op == Turns) {
                c.turn = c.target.id;
                c.turnPage = c.page;
                c.turnMore = c.more;
                c.turnIndex = c.index;
                request(mesh, Turn, c.task);
            } else if (c.op == Spaces) {
                c.project = c.target.id;
                request(mesh, Tasks, c.project);
            } else {
                c.task = c.target.id;
                c.session = c.target;
                c.savedRows = c.rows;
                c.listIndex = c.index;
                c.listPage = c.page;
                c.listOp = c.op;
                c.listMore = c.more;
                if (c.op == Approvals) {
                    c.taskState = 5;
                    c.detail = "Check task status with Down.";
                    request(mesh, Approval, c.task);
                } else
                    request(mesh, Read, c.task);
            }
        }
        break;
    }
    case View::Compose:
        return edit(mesh, code);
    case View::Detail:
        if (left || right)
            move(left ? Up : Down, 3);
        else if (wire::EXTENDED && (code == 't' || code == 'T'))
            request(mesh, Turns, c.task);
        else if (code == Up)
            request(mesh, History, c.task);
        else if (code == Down)
            request(mesh, Read, c.task);
        else if (enter) {
            if (c.index == 0)
                request(mesh, c.taskState == 5 ? Approval : c.taskState == 9 ? Report : Read, c.task);
            else if (c.index == 1)
                request(mesh, Activity, c.task);
            else if (c.taskState == 2 || c.taskState == 4 || c.taskState == 5)
                show(View::Confirm);
            else
                compose(c.session, true);
        }
        break;
    case View::Reader:
    case View::Result:
    case View::Review: {
        const bool review = c.view == View::Review;
        if (!review && c.object && (code == 'r' || code == 'R')) {
            request(mesh, c.op, c.task, 0, {}, true);
            break;
        }
        bool next = false;
        visible(c.body, review ? 106 : c.view == View::Result ? 122 : 158, c.line, next);
        const bool forward = right || code == Down;
        const bool earlier = left || code == Up;
        if (forward && next) {
            ++c.line;
            break;
        }
        if (review) {
            if (left && c.yes)
                c.yes = false;
            else if (earlier && c.line) {
                --c.line;
                c.yes = false;
            } else if (right && !next)
                c.yes = true;
            else if (enter && !next)
                request(mesh, c.yes ? Allow : Deny, c.approval);
        } else if (earlier && c.line)
            --c.line;
        else if (forward && c.more && c.page < 255)
            request(mesh, c.op, c.task, c.page + 1);
        else if (earlier && c.page)
            request(mesh, c.op, c.task, c.page - 1);
        else if (enter && c.view == View::Result)
            compose(c.session, true);
        else if (enter && c.op == Turn)
            returnToTurns();
        else if (enter)
            selectTask();
        break;
    }
    case View::Confirm:
        if (left || right)
            c.yes = right;
        if (enter) {
            if (c.yes)
                request(mesh, Stop, c.task);
            else
                selectTask();
        }
        break;
    }
    return true;
}

void drawView(slint::ListFrame &p)
{
    if (c.demo) {
        p.box(93, 0, 45, 16, INK);
        p.text(96, 0, 42, trStatic(p.language, "DEMO"), 12, AMBER);
    }
    switch (c.view) {
    case View::Main: {
        const char *status = !c.gateway ? "Setup" : connected() ? "Online" : "No reply";
        p.title("MeshWork", c.demo ? "DEMO / Mac" : "Mac / " + c.preset);
        p.box(5, 39, 310, 47, INK, 5);
        const char *gateway = c.demo                   ? "GO GATEWAY"
                              : objects.dreAvailable() ? "MW3.2 GATEWAY"
                              : wire::EXTENDED         ? "MW3.1 GATEWAY"
                                                       : "MW3 GATEWAY";
        p.text(13, 44, 114, trStatic(p.language, gateway), 12, AMBER);
        p.text(13, 60, 114, trStatic(p.language, status), 14, AMBER);
        const char *labels[] = {"Review", "Active", "Queue"};
        for (unsigned i = 0; i < 3; i++) {
            int x = 133 + i * 60;
            p.box(x, 46, 1, 33, MUTED);
            p.text(x + 1, 41, 58, i < 2 ? count(i) : std::to_string(c.outbox.size()), 20, AMBER, Align::Center);
            p.text(x + 1, 67, 58, trStatic(p.language, labels[i]), 12, AMBER, Align::Center);
        }
        const std::string info[] = {count(0), count(2), trStatic(p.language, "Create"), count(3), trStatic(p.language, status)};
        for (unsigned i = 0; i < 5; i++)
            p.row(89 + 25 * i, 25, c.index == i, ICONS[i], trStatic(p.language, MENUS[i]), info[i]);
        p.footer("Back", c.demo ? "D Exit" : "D Demo", "N New", "Open");
        break;
    }
    case View::Gateway: {
        p.title(trStatic(p.language, "Link and queue"), c.demo ? c.preset : std::string(profile()) + " / " + c.preset);
        p.text(12, 43, 296, "M9  >  Meshtastic  >  Mac", 16);
        const char *labels[] = {"LoRa TX", "Go gateway", "Pending on M9", "PSRAM / SD"};
        const std::string info[] = {trStatic(p.language, c.tx ? "Enabled" : "Off"),
                                    trStatic(p.language, connected() ? "Online" : "No recent reply"),
                                    std::to_string(c.outbox.size()) + " / 5",
                                    c.demo ? trStatic(p.language, "Demo")
                                           : std::to_string((objects.cacheBytes() + 1023) / 1024) + " KiB / " +
                                                 trStatic(p.language, objects.dreAvailable() ? "Ready" : "Off")};
        for (unsigned i = 0; i < 4; i++) {
            if (!(i % 2))
                p.box(6, 66 + 20 * i, 308, 20, SHADE);
            p.text(12, 68 + i * 20, 147, trStatic(p.language, labels[i]), 14);
            p.right(305, 70 + i * 20, 141, info[i]);
        }
        const char *choices[] = {"Sync overview", "Open queue",
                                 c.demo ? (c.online ? "Go offline" : "Reconnect") : "Change gateway"};
        p.row(157, 40, true, icons::Network, trStatic(p.language, choices[c.index]),
              c.demo ? trStatic(p.language, "Demo") : nodeId(c.gateway));
        p.footer("Back", "Up / Dn", "", "Select");
        break;
    }
    case View::Outbox:
        p.title(trStatic(p.language, "Send queue"), std::to_string(c.outbox.size()) + " / 5");
        if (c.outbox.empty())
            paragraph(p, trStatic(p.language, "No queued commands."), 120);
        for (unsigned i = 0; i < c.outbox.size(); i++) {
            auto &q = c.outbox[i];
            const auto wait = busyRemaining(q.busyStarted, q.busyDuration);
            p.row(37 + 36 * i, 36, i == c.index, icons::Chat, q.title,
                  wait ? std::to_string(wait) + " " + trStatic(p.language, "sec")
                       : trStatic(p.language, q.frame.bytes[3] == Create ? "New" : "Reply"),
                  std::string(reinterpret_cast<const char *>(q.frame.bytes + HEADER), q.frame.size - HEADER));
        }
        p.footer("Back", "Up / Dn", "Del",
                 c.index < c.outbox.size() && busyRemaining(c.outbox[c.index].busyStarted, c.outbox[c.index].busyDuration)
                     ? "Wait"
                     : "Send");
        break;
    case View::List:
    case View::Nodes:
        list(p);
        break;
    case View::Pair: {
        p.title(trStatic(p.language, "Use this gateway?"), "PKI");
        p.text(12, 42, 296, nodeId(c.target.id) + " " + c.target.name);
        p.text(12, 63, 296, trStatic(p.language, "Check this key on the Mac"), 14);
        constexpr char KEY_DIGITS[] = "0123456789abcdef";
        for (size_t line = 0; line < 4; ++line) {
            std::string text;
            for (size_t i = 0; i < 8; ++i) {
                const auto b = c.selected[line * 8 + i];
                text += KEY_DIGITS[b >> 4];
                text += KEY_DIGITS[b & 15];
                text += ' ';
            }
            p.text(12, 84 + 19 * line, 296, text, 14);
        }
        chooseButton(p, "Cancel", "Connect");
        break;
    }
    case View::Compose: {
        const auto &current = draft();
        p.title(trStatic(p.language, c.task ? "Reply" : "New task"), c.russian ? "RU" : "EN");
        p.icon(icons::Tool, 11, 43);
        p.text(33, 41, 176, c.target.name, 16);
        p.right(310, 44, 95, trStatic(p.language, c.task ? "Session" : "Project"));
        p.box(5, 64, 310, 109, INK, 5, 1);
        const bool empty = current.empty();
        const auto size = current.size();
        auto &text = c.composer;
        text.assign(current);
        if (empty)
            text = trStatic(p.language, "What should I do?");
        else
            text += "_";
        const auto suffix = visibleSuffix(text, 292, 94);
        p.text(13, 71, 292, suffix, 14, empty ? MUTED : INK, Align::Start, 94);
        p.text(10, 177, 200, trStatic(p.language, connected() ? "Via Mac" : "Queue on M9"), 12, MUTED);
        p.right(311, 177, 106, std::to_string(size) + " / 160 B");
        p.text(10, 195, 300, trStatic(p.language, c.task ? "Continue this session" : "Left / Right changes project"), 12, MUTED);
        p.footer("Back", "Up RU/EN", "Delete", connected() ? "Send" : "Queue");
        break;
    }
    case View::Estimate:
        p.title(trStatic(p.language, c.op == History ? "Task history" : "Result"), profile());
        paragraph(p,
                  std::to_string(estimate().bytes) + " B\n" + trStatic(p.language, "Frames without cache") + " " +
                      std::to_string(estimate().frames),
                  144);
        p.footer("Back", "", "", "Open");
        break;
    case View::Paused: {
        const auto wait = busyRemaining();
        p.title(trStatic(p.language, "Download paused"), profile());
        std::string text = std::to_string(objects.done()) + " / " + std::to_string(objects.parts()) + " " +
                           trStatic(p.language, "fragments") + "\n";
        if (wait)
            text += retryIn(p.language, wait) + "\n";
        paragraph(p, text + trStatic(p.language, "Task not stopped."), 144);
        p.footer("Cancel", "", "", wait ? "Wait" : "Resume");
        break;
    }
    case View::Wait: {
        const auto wait = busyRemaining();
        p.title("MeshWork", c.object ? std::string(profile()) + " / " + nodeId(c.gateway) : nodeId(c.gateway));
        p.row(50, 40, false, icons::Network, trStatic(p.language, "Radio"),
              trStatic(p.language, c.delivered ? "Delivered"
                                   : c.failed  ? "Failed"
                                               : "Sent"));
        p.row(90, 40, false, icons::Tool, trStatic(p.language, "Gateway"),
              trStatic(p.language, wait               ? "Busy"
                                   : expired()        ? "No reply"
                                   : c.retry.attempts ? "Repair"
                                                      : "Waiting"));
        if (wait)
            p.text(12, 136, 296, retryIn(p.language, wait), 14);
        else if (c.object && objects.parts() && !expired())
            p.text(12, 157, 296,
                   std::string(profile()) + "  " + std::to_string(objects.done()) + " / " + std::to_string(objects.parts()) +
                       " " + trStatic(p.language, "fragments"),
                   14);
        else
            p.text(12, 157, 296, trStatic(p.language, expired() ? "Retry uses the same request ID." : "Esc leaves this screen."),
                   14);
        if (wait && c.object && objects.parts())
            p.text(12, 160, 296,
                   std::to_string(objects.done()) + " / " + std::to_string(objects.parts()) + " " +
                       trStatic(p.language, "fragments"),
                   14);
        if (wire::EXTENDED && c.object)
            p.text(12, 184, 296, trStatic(p.language, "Esc cancels transfer only."), 14);
        p.footer("Back", wire::EXTENDED && c.object ? "P Pause" : "", "", expired() ? "Retry" : "Wait");
        break;
    }
    case View::Error:
        p.title("MeshWork", trStatic(p.language, reloadTurns() ? "Turns" : "Check link"));
        paragraph(p, c.localError ? trStatic(p.language, c.error.c_str()) : c.error.c_str(), 160);
        p.footer("Back", reloadTurns() ? "R" : "", "", reloadTurns() ? "Refresh" : "Menu");
        break;
    case View::Detail:
        detail(p);
        break;
    case View::Reader: {
        p.title(c.op == Turn ? std::string(trStatic(p.language, "Turns")) + " / " + std::to_string(c.turn)
                             : trStatic(p.language, c.op == Activity ? "Activity" : "Task history"),
                c.cached   ? trStatic(p.language, "Cached / R Sync")
                : c.object ? std::string(profile()) + " / R Sync"
                           : trStatic(p.language, STATES[c.taskState]));
        if (c.op == Activity && std::count(c.body.begin(), c.body.end(), '\n') < 6 &&
            wrappedPrefix(c.body, 278, 158) == c.body.size()) {
            bool more = false;
            auto steps = visible(c.body, 158, c.line, more);
            size_t start = 0;
            int y = 45;
            while (start < steps.size() && y < 195) {
                auto end = steps.find('\n', start);
                p.box(12, y + 4, 10, 10, INK, 5);
                p.text(32, y, 278, steps.substr(start, end - start), 14);
                if (end == std::string_view::npos)
                    break;
                p.box(16, y + 12, 2, 17, MUTED);
                y += 26;
                start = end + 1;
            }
        } else
            paragraph(p, c.body, 158);
        p.footer("Back", "Earlier", "Later", c.op == Turn ? "Turns" : "Task");
        break;
    }
    case View::Result: {
        p.title(trStatic(p.language, "Result"), c.cached   ? trStatic(p.language, "Cached / R Sync")
                                                : c.object ? std::string(profile()) + " / R Sync"
                                                           : c.session.name);
        bool more = false;
        auto text = visible(c.body, 122, c.line, more);
        const bool summary = !more && !c.line && wrappedPrefix(text, 296, 54) == text.size();
        p.box(6, 41, 308, summary ? 65 : 135, INK, 5);
        if (summary)
            p.text(12, 128, 296, trStatic(p.language, "Summary received"), 16);
        p.text(12, 48, 296, text, 14, AMBER, Align::Start, 122);
        p.text(12, 187, 296, trStatic(p.language, more || c.more ? "Right for details" : "End of result"), 14);
        p.footer("Back", "Prev", "More", "Reply");
        break;
    }
    case View::Review: {
        p.title(trStatic(p.language, "Approval"), c.session.subtitle);
        const std::string_view body = c.body;
        if (const auto split = body.find('\n'); !c.line && split != std::string_view::npos &&
                                                measure(body.substr(0, split)) <= 292 &&
                                                wrappedPrefix(body.substr(split + 1), 296, 88) == body.size() - split - 1) {
            p.box(6, 42, 308, 27, INK, 5);
            p.text(13, 47, 292, body.substr(0, split), 14, AMBER);
            p.text(12, 75, 296, body.substr(split + 1), 14, INK, Align::Start, 88);
        } else
            paragraph(p, c.body, 106);
        chooseButton(p, "Deny", "Allow once");
        break;
    }
    case View::Confirm:
        p.title(trStatic(p.language, "Stop task?"), c.session.subtitle);
        p.box(6, 42, 308, 28, INK, 5);
        p.text(13, 48, 294, c.session.name, 14, AMBER);
        p.text(10, 84, 300, trStatic(p.language, "Interrupt this task? Completed changes will remain."), 14, INK, Align::Start,
               75);
        chooseButton(p, "Cancel", "Stop");
        break;
    }
}

void draw(slint::ListFrame &frame)
{
    frame.frame.mode = slint::Work;
    drawView(frame);
}
} // namespace flipctl::meshwork
#if defined(M9_SIM_TEST)
#include "slint/checks/meshwork-fixtures.inc"
#endif
#endif
