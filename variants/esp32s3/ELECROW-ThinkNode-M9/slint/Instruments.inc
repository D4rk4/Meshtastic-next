// Included in Screen. Slint paints the text and panels. The scan head and
// RSSI plot update a small 1-bit patch independently of the rest of the UI.
tools::SignalTrace trace;
bool traceScanning = false;
unsigned toolPage = 0, toolPages = 1;
bool tracing = false;
bool routeReport = false, packetDetail = false;
unsigned packetCursor = 0;
tools::PacketLog::Entry packetSelected{};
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
        if (node == own || !node || node == UINT32_MAX || record.hopsAway != 0)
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
        if (tool == Action::Packets) {
            packetDetail = false;
            packetCursor = toolPage = 0;
        }
        notify(ok ? "Cleared" : "Clear unavailable");
        return true;
    }
    if (tool == Action::Route && mesh.routeHops()) {
        if (key.code == 'r' || key.code == 'R') {
            routeReport = !routeReport;
            toolPage = 0;
            return true;
        }
        if (routeReport && (key.code == Enter || key.code == Escape)) {
            routeReport = false;
            toolPage = 0;
            return true;
        }
        if (!routeReport && key.code == Enter) {
            const auto node = mesh.routeHop(std::min(toolPage, mesh.routeHops() - 1));
            if (!node || node == UINT32_MAX || node == mesh.status().own || !find(node))
                notify("Node unavailable");
            else {
                selectedNode = node;
                samples = 0;
                push(Page::Detail);
            }
            return true;
        }
    }
    if (tool == Action::Packets) {
        const auto *log = mesh.packetLog();
        const unsigned count = log ? log->size() : 0;
        if (packetDetail && (key.code == Enter || key.code == Escape)) {
            packetDetail = false;
            toolPage = packetCursor / 6;
            return true;
        }
        if (!packetDetail && count && key.code == Enter) {
            packetCursor = std::min(packetCursor, count - 1);
            packetSelected = *log->latest(packetCursor);
            packetDetail = true;
            toolPage = 0;
            return true;
        }
        if (!packetDetail && count && (key.code == Up || key.code == Down)) {
            packetCursor = (packetCursor + (key.code == Up ? count - 1 : 1)) % count;
            toolPage = packetCursor / 6;
            return true;
        }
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
            notify("No direct peers");
            return true;
        }
        started = active->startScan(ticks(), peer, channel, mesh.status().own, key.code != ' ', gate, mesh);
    }
    if (!started)
        notify("Unavailable");
    else if (tool == Action::Detector)
        notify("Started");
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
        return id && id != UINT32_MAX && id != s.own && n.hopsAway == 0;
    };
    const unsigned count = std::count_if(nodes.begin(), nodes.end(), eligible);
    const unsigned peerPages = std::max(1u, detector ? (count + 3) / 4 : count);
    const unsigned contactPages = detector && active ? (active->confirmed() + 3) / 4 : 0;
    toolPages = peerPages + contactPages;
    toolPage = std::min(toolPage, toolPages - 1);
    const bool contactPage = detector && toolPage >= peerPages;
    uint32_t scanPeer = 0;
    unsigned scanChannel = 0;
    const bool ownScan = !detector && scannerPeer(scanPeer, scanChannel) && active && active->total() && active->peer() == scanPeer;
    const auto header = contactPage ? format("%s %u / %u", text("Contacts"), toolPage - peerPages + 1, contactPages)
                        : detector ? text(running ? "ACTIVE" : "PASSIVE")
                        : running ? format("%s %u / %u", text("SCAN"), active->sent(), active->total())
                        : ownScan && active->state() == tools::ActiveTools::Result::Timeout ? text("No reply")
                        : ownScan && active->state() == tools::ActiveTools::Result::Failed ? text("Send failed")
                        : ownScan && active->state() == tools::ActiveTools::Result::Complete ? text("Done")
                        : count ? format("%u/%u  R:6x", toolPage + 1, count) : "R:6x";
    p.title(text(detector ? "Mesh detector" : "Signal scanner"), header);
    if (detector) {
        p.box(5, 41, 135, 170, INK, 7);
        if (running && active->lastHeard())
            p.text(10, 149, 125, format("%s !%08x", text("Heard"), unsigned(active->lastHeard())), 12, AMBER, Align::Center);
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
        if (!detector) {
            trace = {};
            traceScanning = false;
        }
        p.text(detector ? 145 : 8, detector ? 103 : 60, detector ? 168 : 304,
               text("No direct peers"), 14, detector ? INK : AMBER, Align::Center);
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
            const bool valid = tools::freshSignal(n.signalValid, n.signalAt, ticks());
            p.text(150, y, 65, shortName(n), 20);
            p.right(310, y + 3, 92, valid ? format("%d dBm", n.rssi) : "-- dBm", 14);
            meter(p, 150, y + 26, 160, valid ? (n.rssi ? n.rssi : 1) : 0, INK);
            if (row == 3)
                break;
        } else {
            const auto now = ticks();
            const bool passiveValid = tools::freshSignal(n.signalValid, n.signalAt, now);
            const bool scanning = active && active->total() && active->peer() == n.id;
            const auto *measured = scanning ? active->scanSample() : nullptr;
            const bool valid = scanning ? measured && tools::freshSignal(true, measured->at, now) : passiveValid;
            if (scanning) {
                trace = {};
                traceScanning = true;
                for (unsigned i = 0; i < active->responseCount(); ++i) {
                    const auto *sample = active->scanSample(i);
                    if (sample && tools::freshSignal(true, sample->at, now))
                        trace.sample(n.id, sample->request, sample->rssi, true, sample->at);
                }
            } else {
                if (traceScanning || trace.peer != n.id)
                    trace = {};
                traceScanning = false;
                trace.discardExpired(now);
                if (passiveValid)
                    trace.sample(n.id, n.signalSequence, n.rssi, true, n.signalAt);
            }
            const int rssi = measured ? measured->rssi : n.rssi;
            const float snr = measured ? measured->snr : n.snr;
            const uint32_t signalAt = scanning && measured ? measured->at : n.signalAt;
            p.text(14, 45, 80, shortName(n), 20, AMBER);
            p.text(96, 49, 102, valid ? age(uint32_t(now - signalAt) / 1000 + 1, 1) : "--", 12, AMBER, Align::Center);
            p.right(304, 45, 104, valid ? format("%d dBm", rssi) : "-- dBm", 20, AMBER);
            p.text(15, 70, 190, n.user.long_name, 14, AMBER);
            p.right(304, 70, 100, valid ? format("SNR %.1f", snr) : "SNR --", 14, AMBER);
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
    const unsigned hops = mesh.routeHops();
    if (!hops)
        routeReport = false;
    if (hops && !routeReport) {
        toolPages = hops;
        toolPage = std::min(toolPage, hops - 1);
        const unsigned first = toolPage / 3 * 3;
        for (unsigned row = 0; row < 3 && first + row < hops; ++row) {
            const unsigned index = first + row;
            const auto id = mesh.routeHop(index);
            const auto *node = find(id);
            const bool selected = index == toolPage;
            const int y = 120 + row * 29;
            if (selected)
                p.box(5, y, 310, 27, INK, 5);
            const auto ink = selected ? AMBER : INK;
            p.text(12, y + 3, 32, mesh.routeReturning(index) ? "<" : ">", 14, ink);
            p.text(44, y + 3, 136, node ? shortName(*node) : id == UINT32_MAX ? trStatic(p.language, "Unknown") : format("!%08x", unsigned(id)), 14, ink);
            p.right(307, y + 3, 121, id && id != UINT32_MAX ? format("!%08x", unsigned(id)) : "--", 12, ink);
        }
        p.footer("Back", "Up / Dn", "R", "Details");
        return;
    }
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
    p.footer("Back", toolPage ? "Prev" : "", toolPage + 1 < toolPages ? "Next" : "", hops ? "R" : "Close");
}

void statsPanel(slint::ListFrame &p)
{
    const auto text = [&](const char *label) { return trStatic(p.language, label); };
    const auto s = mesh.toolStats();
    const auto *log = mesh.packetLog();
    const unsigned rate = s.requests ? uint64_t(s.hits) * 100 / s.requests : 0;
    const unsigned nodes = log ? log->statisticsSize() : 0;
    const unsigned nodePages = std::max(1u, nodes);
    toolPages = 2 + nodePages;
    toolPage = std::min(toolPage, toolPages - 1);
    if (toolPage >= 2) {
        p.title(text("Statistics"), format("%s %u / %u", text("Nodes"), toolPage - 1, nodePages));
        if (!log || !log->available()) {
            p.text(10, 104, 300, text("Statistics unavailable"), 14, INK, Align::Center);
        } else if (!nodes) {
            p.text(10, 104, 300, text("No packet data"), 14, INK, Align::Center);
        } else {
            const auto &n = *log->statistics(toolPage - 2);
            p.box(5, 41, 310, 40, INK, 5);
            const auto *peer = find(n.node);
            p.text(12, 45, 154, peer ? shortName(*peer) : format("!%08x", unsigned(n.node)), 16, AMBER);
            p.right(305, 46, 138, format("ALL %u", unsigned(n.total)), 14, AMBER);
            p.text(12, 64, 280, format("!%08x", unsigned(n.node)), 12, AMBER);
            for (unsigned i = 0; i < unsigned(tools::PacketLog::Kind::Count); ++i) {
                const int x = 10 + (i % 2) * 153, y = 87 + (i / 2) * 26;
                p.text(x, y, 65, tools::PacketLog::label(tools::PacketLog::Kind(i)), 12);
                p.right(x + 145, y, 80, std::to_string(n.counts[i]), 14);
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
    if (packetDetail) {
        const auto &e = packetSelected;
        char clock[12] = "--:--:--";
        const time_t stamp = e.at;
        std::tm local{};
        if (e.at && localtime_r(&stamp, &local))
            strftime(clock, sizeof(clock), "%H:%M:%S", &local);
        const auto *sender = find(e.from);
        const auto *recipient = find(e.to);
        const auto senderName = sender && *sender->user.long_name ? std::string(sender->user.long_name) : format("!%08x", unsigned(e.from));
        const auto recipientName = e.to == UINT32_MAX ? std::string("ALL") :
                                   recipient && *recipient->user.long_name ? std::string(recipient->user.long_name) :
                                   format("!%08x", unsigned(e.to));
        const auto *port = tools::PacketLog::portLabel(e.port);
        std::string details = format("%s  CH %u  #%08x\n", clock, e.channel, unsigned(e.packetId));
        details += format("%s: %s  !%08x\n", text("FROM"), senderName.c_str(), unsigned(e.from));
        details += e.to == UINT32_MAX ? "TO: ALL\n" : format("TO: %s  !%08x\n", recipientName.c_str(), unsigned(e.to));
        details += port ? port : format("PORT %u", e.port);
        if (e.extra.telemetry && *tools::PacketLog::telemetryLabel(e.extra.telemetry)) {
            details += " / ";
            details += tools::PacketLog::telemetryLabel(e.extra.telemetry);
        }
        details += e.hasRssi ? format("\nRSSI %d dBm   SNR %.1f", e.rssi, e.snr) : "\nRSSI --";
        const auto appendRoute = [&](const char *label, const auto &nodes, unsigned count) {
            if (!count)
                return;
            details += '\n';
            details += label;
            for (unsigned i = 0; i < std::min<unsigned>(count, nodes.size()); ++i)
                details += nodes[i] == UINT32_MAX ? " > ?" : format(" > !%08x", unsigned(nodes[i]));
        };
        appendRoute("TX", e.extra.towards, e.extra.towardsCount);
        appendRoute("RX", e.extra.back, e.extra.backCount);
        std::string_view remaining = details, shown;
        toolPages = 0;
        do {
            const auto length = wrappedPrefix(remaining, 294, 162);
            if (toolPages++ <= toolPage)
                shown = remaining.substr(0, length);
            if (!length)
                break;
            remaining.remove_prefix(length);
        } while (!remaining.empty());
        toolPage = std::min(toolPage, toolPages - 1);
        p.title(text("Packet log"), format("%u / %u", toolPage + 1, toolPages));
        p.text(12, 42, 294, shown, 14, INK, Align::Start, 162);
        p.footer("Back", toolPage ? "Prev" : "", toolPage + 1 < toolPages ? "Next" : "", "Close");
        return;
    }
    toolPages = std::max(1u, log ? (log->size() + 5) / 6 : 1u);
    packetCursor = log && log->size() ? std::min(packetCursor, log->size() - 1) : 0;
    toolPage = packetCursor / 6;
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
            const bool selected = packetCursor == toolPage * 6 + i;
            const auto ink = selected ? AMBER : INK;
            if (selected)
                p.box(5, y, 310, 26, INK, 5);
            else
                p.box(10, y + 25, 300, 1);
            const auto *sender = find(e->from);
            p.text(11, y + 4, 71, sender ? shortName(*sender) : format("!%08x", unsigned(e->from)), 14, ink);
            p.text(85, y + 4, 62, e->to == UINT32_MAX ? format("%u:ALL", e->channel)
                                                      : format("%u:%04x", e->channel, unsigned(e->to & 0xffff)), 12, ink);
            const auto kind = tools::PacketLog::kind(e->port);
            p.text(148, y + 4, 54, kind == tools::PacketLog::Kind::Other ? format("#%u", e->port)
                                                                         : tools::PacketLog::label(kind), 12, ink);
            meter(p, 205, y + 8, 45, e->hasRssi ? (e->rssi ? e->rssi : 1) : 0, ink);
            p.right(306, y + 4, 50, e->hasRssi ? std::to_string(e->rssi) : "--", 14, ink);
        }
    }
    p.footer("Back", "Up / Dn", "C Clear", "Details");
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
