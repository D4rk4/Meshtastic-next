// Included in Screen. Slint paints the text and panels. The scan head and
// RSSI plot update a small 1-bit patch independently of the rest of the UI.
tools::SignalTrace trace;
unsigned toolPage = 0, toolPages = 1;
bool tracing = false;
uint32_t instrumentTick = 0;

bool instrument() const { return cursor.page == Page::Info && tool != Action::Settings; }

tools::ActiveTools::Gate instrumentGate() const
{
    using Mode = tools::ActiveTools::Mode;
    const auto status = mesh.status();
    const Mode page = !instrument() ? Mode::Idle : tool == Action::Detector ? Mode::Detector :
                      tool == Action::Scanner ? Mode::Scanner : Mode::Idle;
    return {page, true, status.locked || mesh.redacted() || mesh.screenLocked() || mesh.pairing(), status.tx};
}

bool advanceInstruments()
{
    auto *active = mesh.activeTools();
    if (!active)
        return false;
    const auto before = active->state();
    const auto sent = active->sent();
    active->tick(ticks(), instrumentGate(), mesh);
    return before != active->state() || sent != active->sent();
}

bool scannerPeer(uint32_t &id, unsigned &channel) const
{
    const auto own = mesh.status().own;
    unsigned index = 0;
    for (const auto &[node, record] : mesh.nodes()) {
        if (node == own || !node || node == UINT32_MAX)
            continue;
        if (index++ == toolPage) {
            id = node;
            channel = record.channel;
            return true;
        }
    }
    return false;
}

bool instrumentInput(Key key)
{
    auto *active = mesh.activeTools();
    if (tool == Action::Scanner && (key.code == Up || key.code == Down) && active &&
        active->mode() == tools::ActiveTools::Mode::Scanner)
        active->stop();
    if ((tool == Action::Statistics || tool == Action::Packets) && (key.code == 'c' || key.code == 'C')) {
        const bool ok = tool == Action::Statistics ? mesh.clearToolStats() : mesh.clearPacketLog();
        notify(ok ? "Cleared" : "Clear unavailable");
        return true;
    }
    if (tool != Action::Detector && tool != Action::Scanner)
        return false;
    if (key.code != ' ' && !(tool == Action::Scanner && (key.code == 'r' || key.code == 'R')))
        return false;
    if (!active) {
        notify("Unavailable");
        return true;
    }
    if (active->mode() != tools::ActiveTools::Mode::Idle) {
        active->stop();
        notify("Stopped");
        return true;
    }
    const auto gate = instrumentGate();
    bool started = false;
    if (tool == Action::Detector) {
        started = active->startDetector(ticks(), gate, mesh);
    } else {
        uint32_t peer = 0;
        unsigned channel = 0;
        if (!scannerPeer(peer, channel)) {
            notify("No peers available");
            return true;
        }
        started = active->startScan(ticks(), peer, channel, mesh.status().own, key.code != ' ', gate, mesh);
    }
    notify(started ? "Started" : "Unavailable");
    return true;
}

void paintInstrument(Raster &out)
{
    instrumentTick = ticks();
    if (tool == Action::Detector) {
        const auto *active = mesh.activeTools();
        const bool running = active && active->mode() == tools::ActiveTools::Mode::Detector;
        tools::beacon(out, running ? instrumentTick / 200 : 0);
    }
    else if (tool == Action::Route)
        tools::routeLink(out, instrumentTick / 200, tracing);
    else if (tool == Action::Scanner)
        trace.paint(out);
}

void meter(slint::ListFrame &p, int x, int y, int width, int value, uint32_t ink)
{
    p.box(x, y, width, 9, ink, 2, 1);
    const int level = tools::level(value, width - 4);
    if (level)
        p.box(x + 2, y + 2, level, 5, ink);
}

void signalPanel(slint::ListFrame &p, const Status &s)
{
    const auto text = [&](const char *label) { return trStatic(p.language, label); };
    const bool detector = tool == Action::Detector;
    const auto *active = mesh.activeTools();
    const bool running = active && active->mode() == (detector ? tools::ActiveTools::Mode::Detector : tools::ActiveTools::Mode::Scanner);
    const auto &nodes = mesh.nodes();
    const auto eligible = [&](const auto &item) {
        const auto &[id, n] = item;
        return id && id != UINT32_MAX && id != s.own && (!detector || n.hopsAway == 0);
    };
    const unsigned count = std::count_if(nodes.begin(), nodes.end(), eligible);
    const unsigned peerPages = std::max(1u, detector ? (count + 3) / 4 : count);
    const unsigned contactPages = detector && active ? (active->confirmed() + 3) / 4 : 0;
    toolPages = peerPages + contactPages;
    toolPage = std::min(toolPage, toolPages - 1);
    const bool contactPage = detector && toolPage >= peerPages;
    const auto header = contactPage ? format("%s %u / %u", text("Contacts"), toolPage - peerPages + 1, contactPages)
                        : detector ? text(running ? "ACTIVE" : "PASSIVE")
                        : running ? format("%s %u / %u", text("SCAN"), active->sent(), active->total())
                        : count ? format("%u/%u  R:6x", toolPage + 1, count) : "R:6x";
    p.title(text(detector ? "Mesh detector" : "Signal scanner"), header);
    if (detector) {
        p.box(5, 41, 135, 170, INK, 7);
        p.text(10, 168, 125, format("%u", count), 20, AMBER, Align::Center);
        p.text(10, 190, 125, text("DIRECT PEERS"), 12, AMBER, Align::Center);
    } else {
        p.box(5, 41, 310, 110, INK, 6);
    }
    if (contactPage) {
        for (unsigned row = 0; row < 4; ++row) {
            const auto *contact = active->contact((toolPage - peerPages) * 4 + row);
            if (!contact)
                break;
            const int y = 44 + 42 * row;
            p.text(150, y, 160, format("!%08x", unsigned(contact->node)), 14);
            p.text(150, y + 20, 160, text("NODEINFO TO YOU"), 12);
        }
        p.footer("Back", "Prev", toolPage + 1 < toolPages ? "Next" : "", running ? "SP Stop" : "SP Start");
        return;
    }
    if (!count) {
        if (!detector)
            trace = {};
        p.text(detector ? 145 : 8, detector ? 103 : 60, detector ? 168 : 304,
               text(detector ? "No direct peers" : "No peers available"), 14, detector ? INK : AMBER, Align::Center);
        p.footer("Back", "", contactPages ? "Next" : "", running ? "SP Stop" : detector ? "SP Start" : "SP Scan");
        return;
    }
    unsigned index = 0;
    const unsigned first = detector ? toolPage * 4 : toolPage;
    for (const auto &item : nodes) {
        if (!eligible(item) || index++ < first)
            continue;
        const auto &n = item.second;
        if (detector) {
            const unsigned row = index - first - 1;
            const int y = 44 + 42 * row;
            p.text(150, y, 65, shortName(n), 20);
            p.right(310, y + 3, 92, n.rssi ? format("%d dBm", n.rssi) : "-- dBm", 14);
            meter(p, 150, y + 26, 160, n.rssi, INK);
            if (row == 3)
                break;
        } else {
            trace.sample(n.id, n.signalSequence ? n.signalSequence : n.lastHeard, n.rssi);
            p.text(14, 45, 80, shortName(n), 20, AMBER);
            p.text(96, 49, 102, age(s.now, n.lastHeard), 12, AMBER, Align::Center);
            p.right(304, 45, 104, n.rssi ? format("%d dBm", n.rssi) : "-- dBm", 20, AMBER);
            p.text(15, 70, 190, n.user.long_name, 14, AMBER);
            p.right(304, 70, 100, format("SNR %.1f", n.snr), 14, AMBER);
            const auto [low, high] = std::minmax_element(trace.samples, trace.samples + trace.size);
            p.text(8, 155, 94, text("MIN"), 12, INK, Align::Center);
            p.text(112, 155, 94, text("SAMPLES"), 12, INK, Align::Center);
            p.text(217, 155, 94, text("MAX"), 12, INK, Align::Center);
            p.text(8, 176, 94, trace.size ? format("%d", *low) : "--", 20, INK, Align::Center);
            p.text(112, 176, 94, format("%u", trace.size), 20, INK, Align::Center);
            p.text(217, 176, 94, trace.size ? format("%d", *high) : "--", 20, INK, Align::Center);
            p.box(106, 159, 1, 43);
            p.box(212, 159, 1, 43);
            break;
        }
    }
    p.footer("Back", toolPages > 1 ? "Prev" : "", toolPages > 1 ? "Next" : "", running ? "SP Stop" : detector ? "SP Start" : "SP Scan");
}

void routePanel(slint::ListFrame &p)
{
    const auto result = mesh.info(Action::Route);
    tracing = result.starts_with("Tracing ") || result.starts_with("Wait for ");
    p.title(trStatic(p.language, "Trace route"), trStatic(p.language, tracing ? "Waiting" : "Route report"));
    p.box(5, 41, 310, 74, INK, 6);
    p.text(12, 90, 62, "M9", 12, AMBER, Align::Center);
    p.text(242, 90, 68, name(selectedNode), 12, AMBER, Align::Center);
    std::string_view remaining = result;
    std::string_view shown;
    toolPages = 0;
    do {
        const auto length = wrappedPrefix(remaining, 294, 85);
        if (toolPages++ <= toolPage)
            shown = remaining.substr(0, length);
        if (!length)
            break;
        remaining.remove_prefix(length);
    } while (!remaining.empty());
    toolPage = std::min(toolPage, toolPages - 1);
    p.text(13, 123, 294, shown.empty() ? std::string_view(trStatic(p.language, "No route data")) : shown, 14, INK, Align::Start, 85);
    p.footer("Back", toolPage ? "Prev" : "", toolPage + 1 < toolPages ? "Next" : "", "Close");
}

void statsPanel(slint::ListFrame &p)
{
    const auto text = [&](const char *label) { return trStatic(p.language, label); };
    const auto s = mesh.toolStats();
    const auto *log = mesh.packetLog();
    const unsigned rate = s.requests ? uint64_t(s.hits) * 100 / s.requests : 0;
    const unsigned nodes = log ? log->statisticsSize() : 0;
    const unsigned nodePages = std::max(1u, (nodes + 3) / 4);
    toolPages = 2 + nodePages;
    toolPage = std::min(toolPage, toolPages - 1);
    if (toolPage >= 2) {
        p.title(text("Statistics"), format("%s %u / %u", text("Nodes"), toolPage - 1, nodePages));
        if (!log || !log->available()) {
            p.text(10, 104, 300, text("Statistics unavailable"), 14, INK, Align::Center);
        } else if (!nodes) {
            p.text(10, 104, 300, text("No packet data"), 14, INK, Align::Center);
        } else {
            std::array<const tools::PacketLog::NodeStats *, tools::PacketLog::statsCapacity> ordered{};
            for (unsigned i = 0; i < nodes; ++i)
                ordered[i] = log->statistics(i);
            std::sort(ordered.begin(), ordered.begin() + nodes, [](const auto *a, const auto *b) {
                return a->total != b->total ? a->total > b->total : a->node < b->node;
            });
            p.text(8, 39, 86, text("NODE"), 12);
            p.text(95, 39, 214, "TXT POS INF TEL RTE NBR OTH", 12);
            const unsigned first = (toolPage - 2) * 4;
            for (unsigned row = 0; row < 4 && first + row < nodes; ++row) {
                const auto &n = *ordered[first + row];
                const int y = 60 + row * 33;
                if (!row)
                    p.box(5, y - 2, 310, 31, INK, 5);
                const auto color = row ? INK : AMBER;
                p.text(9, y + 3, 83, format("!%08x", unsigned(n.node)), 14, color);
                const auto bounded = [](uint32_t count) { return unsigned(std::min<uint32_t>(999, count)); };
                p.text(95, y + 3, 215,
                       format("%3u %3u %3u %3u %3u %3u %3u", bounded(n.counts[0]), bounded(n.counts[1]),
                              bounded(n.counts[2]), bounded(n.counts[3]), bounded(n.counts[4]),
                              bounded(n.counts[5]), bounded(n.counts[6])),
                       12, color);
                if (row)
                    p.box(9, y + 30, 302, 1);
            }
        }
        if (log && log->untrackedPackets())
            p.text(8, 197, 304, format(text("%u untracked packets"), log->untrackedPackets()), 12, INK, Align::Center);
        p.footer("Back", "Prev", toolPage + 1 < toolPages ? "Next" : "", "C Clear");
        return;
    }
    p.title(text("Statistics"), text(toolPage ? "Memory   2/2" : "Display   1/2"));
    p.box(5, 41, 310, 59, INK, 6);
    p.text(14, 46, 148, text(toolPage ? "PSRAM FREE" : "MAP CACHE"), 12, AMBER);
    p.right(303, 44, 148, toolPage ? format("%u KiB", s.psramKiB) : s.requests ? format("%u%% hit", rate) : text("Idle"), 20, AMBER);
    if (toolPage)
        p.text(14, 72, 285, format("Stack low %u B     Heap low %u B", s.stack, s.heap), 14, AMBER);
    else {
        p.box(15, 77, 290, 12, AMBER, 2, 1);
        if (rate)
            p.box(18, 80, 284 * rate / 100, 6, AMBER);
    }
    const char *cpu[] = {"UI peak", "Map peak", "LCD flush", "SPI hold"};
    const char *memory[] = {"RX packets", "Nodes", "Map redraws", "Cache misses"};
    const unsigned a[] = {s.uiUs, s.mapUs, s.flushUs, s.spiUs};
    const unsigned b[] = {s.received, s.nodes, s.draws, s.requests - s.hits};
    for (int i = 0; i < 4; ++i) {
        const int x = 7 + (i % 2) * 155, y = 105 + (i / 2) * 44;
        p.text(x + 7, y, 137, text(toolPage ? memory[i] : cpu[i]), 12);
        p.text(x + 7, y + 16, 138, toolPage ? std::to_string(b[i]) : format("%u us", a[i]), 20);
    }
    p.box(159, 107, 1, 80);
    p.text(8, 197, 304, format(text("LCD traffic   %u KiB"), s.lcdKiB), 12, INK, Align::Center);
    p.footer("Back", toolPage ? "Prev" : "", "Next", "C Clear");
}

void packetPanel(slint::ListFrame &p)
{
    const auto text = [&](const char *label) { return trStatic(p.language, label); };
    const auto *log = mesh.packetLog();
    toolPages = std::max(1u, log ? (log->size() + 5) / 6 : 1u);
    toolPage = std::min(toolPage, toolPages - 1);
    p.title(text("Packet log"), format("RX %u  %u/%u", log ? log->count() : 0, toolPage + 1, toolPages));
    if (log && !log->available())
        p.text(8, 110, 304, text("Packet log unavailable"), 14, INK, Align::Center);
    else if (!log || !log->latest(0))
        p.text(8, 110, 304, text("Waiting for packets"), 14, INK, Align::Center);
    else {
        p.text(11, 37, 71, text("FROM"), 12);
        p.text(85, 37, 62, text("CH / TO"), 12);
        p.text(148, 37, 54, text("TYPE"), 12);
        p.right(308, 37, 103, "RSSI / dBm");
        for (unsigned i = 0; i < 6; ++i) {
            const auto *e = log->latest(toolPage * 6 + i);
            if (!e)
                break;
            const int y = 55 + i * 26;
            const auto ink = i ? INK : AMBER;
            if (!i)
                p.box(5, y, 310, 26, INK, 5);
            else
                p.box(10, y + 25, 300, 1);
            p.text(11, y + 4, 71, format("!%08x", unsigned(e->from)), 14, ink);
            p.text(85, y + 4, 62, e->to == UINT32_MAX ? format("%u:ALL", e->channel)
                                                      : format("%u:%04x", e->channel, unsigned(e->to & 0xffff)), 12, ink);
            const auto kind = tools::PacketLog::kind(e->port);
            p.text(148, y + 4, 54, kind == tools::PacketLog::Kind::Other ? format("#%u", e->port)
                                                                         : tools::PacketLog::label(kind), 12, ink);
            meter(p, 205, y + 8, 45, e->hasRssi ? (e->rssi ? e->rssi : 1) : 0, ink);
            p.right(306, y + 4, 50, e->hasRssi ? std::to_string(e->rssi) : "--", 14, ink);
        }
    }
    p.footer("Back", toolPage ? "Prev" : "", toolPage + 1 < toolPages ? "Next" : "", "C Clear");
}

void instrumentPanel(slint::ListFrame &p, const Status &s)
{
    p.frame.mode = slint::Work;
    switch (tool) {
    case Action::Scanner:
    case Action::Detector: signalPanel(p, s); break;
    case Action::Route: routePanel(p); break;
    case Action::Statistics: statsPanel(p); break;
    case Action::Packets: packetPanel(p); break;
    default: break;
    }
}
