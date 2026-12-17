std::array<Icon, 6> rowIcons{};
slint::ListFrame::Storage listStorage;
int activeRow = -1;
int rowTop = 0, rowHeight = 0;

bool renderPage()
{
    const auto previousIcons = rowIcons;
    rowIcons = {};
    const auto page = cursor.page;
    if (page == Page::Home || page == Page::Map || page == Page::Atlas)
        return renderSlint();
    if (!display.available())
        return false;
    const auto s = mesh.status();
    slint::Frame f{};
    f.buttons[0] = tr("Back");
    if (page == Page::Legend) {
        f.mode = slint::Chart;
        f.heading = tr("> Map legend");
        f.extra = tr("POI / Terrain");
        f.buttons[1] = "H Home";
        f.buttons[2] = "I GPS";
        f.buttons[3] = tr("L Close");
        return present(f, s);
    }
    if (page == Page::Pin || (page == Page::Info && !instrument())) {
        f.mode = slint::Reader;
        f.heading = tr(page == Page::Pin ? "> Settings PIN" : tool == Action::Settings ? "> Device info" : "> Tools");
        const auto body = page == Page::Pin ? "PIN   " + std::string(pin.size(), '*') : mesh.info(tool);
        f.name = body.c_str();
        f.buttons[3] = tr(page == Page::Pin ? "Unlock" : "Close");
        return present(f, s);
    }
    if (page == Page::Chat) {
        f.mode = slint::Chat;
        const auto *history = mesh.history(recipient);
        const size_t total = history ? history->size() : 0;
        const uint32_t tail = total ? history->at(total - 1).packetId : 0;
        if (messageOffset && historySize && (tail != historyTail || total != historySize)) {
            size_t added = total > historySize ? total - historySize : 0;
            if (historyTail) {
                for (size_t i = total; i; --i)
                    if (history->at(i - 1).packetId == historyTail) {
                        added = total - i;
                        break;
                    }
            }
            messageOffset = std::min(messageOffset + added, total ? total - 1 : 0);
        }
        historyTail = tail;
        historySize = total;
        const size_t end = total ? total - std::min(messageOffset, total - 1) : 0;
        const auto heading = std::string(tr(recipient < CHANNELS ? "> Channel / " : "> Chat / ")) + name(recipient);
        const auto extra = format("%u / %u", unsigned(end), unsigned(total));
        f.heading = heading.c_str();
        f.extra = extra.c_str();
        f.emptyCaption = tr("No messages yet");
        std::string meta[2], body[2];
        for (size_t i = 0; i < std::min<size_t>(end, 2); ++i) {
            const auto &entry = history->at(end - i - 1);
            message(entry, meta[i], body[i]);
            f.titles[i] = meta[i].c_str();
            f.details[i] = body[i].c_str();
            if (entry.sent)
                f.sentMask |= 1U << i;
        }
        const auto &draft = mesh.editor.text;
        const auto visible = draft.empty() ? std::string(tr("Type a message...")) : draftLine(draft, mesh.editor.cursor);
        const auto bytes = format("%s  %u / %u", russian ? "RU" : "EN", unsigned(draft.size()),
                                  unsigned(mesh.messageLimit(recipient)));
        f.name = visible.c_str();
        f.radio = bytes.c_str();
        f.buttons[1] = tr("Preset");
        const auto *selected = end ? &history->at(end - 1) : nullptr;
        f.buttons[2] = selected && selected->sent &&
                               (selected->status == LogMessage::eFailed || selected->status == LogMessage::eNoResponse)
                           ? tr("Hold Del: Retry")
                           : tr("Hold: Read");
        f.buttons[3] = tr("Send");
        const bool shown = present(f, s);
        if (shown && history && messageOffset == 0)
            mesh.chatSeen(recipient, *history);
        return shown;
    }
    if (page == Page::Reader) {
        f.mode = slint::Reader;
        const auto heading = "> " + name(recipient);
        const auto extra = format("%u / %u", unsigned(readPage + 1), unsigned(pages.size()));
        f.heading = heading.c_str();
        f.extra = extra.c_str();
        f.name = readPage < pages.size() ? pages[readPage].c_str() : "";
        f.buttons[1] = tr("Prev");
        f.buttons[2] = tr("Next");
        f.buttons[3] = tr("Close");
        return present(f, s);
    }
    if (page == Page::Detail) {
        f.mode = slint::Detail;
        f.heading = tr("> Node   /   U options");
        f.historyCaption = tr("RSSI / HISTORY");
        f.emptyCaption = tr("Waiting for data");
        f.buttons[1] = tr("Map");
        f.buttons[2] = tr("> Route");
        f.buttons[3] = tr("Chat");
        const auto *node = find(selectedNode);
        if (!node) {
            f.name = tr("Node no longer available");
            return present(f, s);
        }
        const auto extra = std::string(tr("Packet")) + " " + age(s.now, node->lastHeard);
        const auto label = shortName(*node) + "   " + node->user.long_name;
        f.extra = extra.c_str();
        f.name = label.c_str();
        const auto items = metrics(s, *node);
        for (unsigned i = 0; i < items.size(); ++i) {
            f.titles[i] = tr(METRICS[i]);
            f.details[i] = items[i].c_str();
        }
        f.samples = samples;
        std::copy_n(signal.begin(), samples, f.signal);
        return present(f, s);
    }
    slint::ListFrame rows(f, rowIcons, listStorage, language());
    if (page == Page::QuickEdit) {
        f.mode = slint::Work;
        rows.title(tr("Edit reply"), russian ? "RU" : "EN");
        const auto text = draftLine(replyEditor.text, replyEditor.cursor);
        rows.text(10, 58, 300, text.empty() ? "|" : text, 16, INK, Align::Start, 85);
        rows.text(10, 160, 300, tr("Empty deletes; Diacritic: RU / EN"), 12, INK, Align::Start);
        rows.footer("Cancel", "< Cursor", "Cursor >", "Save");
    } else if (page == Page::WaypointPanel && waypointForm) {
        drawWaypointPanel(rows,s);
    } else if (navigationPanel(rows, s)) {
    } else if (page == Page::Find) {
        findPanel(rows);
    } else if(page==Page::MapHome) {
        mapHomePanel(rows);
    } else if (page == Page::Delete) {
        f.mode = slint::Work;
        rows.title(tr("Delete chat"), tr("Confirm"));
        rows.text(8, 57, 304, name(deleteId), 20, INK, Align::Center);
        rows.text(8, 110, 304, tr("Erase all local messages in this chat?"), 14, INK, Align::Center, 45);
        rows.text(8, 168, 304, tr("Hold Enter to delete"), 20, INK, Align::Center);
        rows.footer("Cancel", "", "", "Hold OK");
    } else if (page == Page::Sensors) {
        const auto *node = find(selectedNode);
        const bool self=selectedNode==s.own;
        rows.title(self?tr("My position"):node?shortName(*node):tr("Node unavailable"),sensorPage?"2 / 2":node&&node->favorite?tr("Favorite"):"1 / 2");
        if (node) {
            auto m=mesh.sensors(selectedNode);
            const auto &pos=node->position;
            const bool us=mesh.imperial();
            if(sensorPage) {
                rows.row(37,30,false,icons::Detector,tr("Air quality"),m.air?format("IAQ %u",m.iaq):"--");
                rows.row(67,30,false,icons::Power,tr("Sensor voltage"),m.environmentPower?format("%.2f V",m.sensorVolts):"--");
                rows.row(97,30,false,icons::Bolt,tr("Sensor current"),m.current?format("%.1f mA",m.milliamps):"--");
                rows.row(127,30,false,icons::Map,tr("Position age"),pos.hasCoordinates()?age(s.now,pos.timestamp):tr("No coordinates"));
                rows.row(157,30,false,icons::Channel,tr("Last packet"),age(s.now,node->lastHeard));
                rows.row(187,30,false,icons::Node,"ID",format("!%08x",selectedNode));
            } else {
                rows.row(37,30,false,icons::Map,pos.hasCoordinates()?format("%.5f, %.5f",pos.latitude/1e7,pos.longitude/1e7):tr("No coordinates"), self?"":tr("U update"));
                rows.row(67,30,false,icons::Peak,tr("Altitude"),m.position?(us?format("%.0f ft",m.altitude*3.28084):format("%d m",m.altitude)):"--");
                rows.row(97,30,false,icons::Power,tr("Voltage"),m.power?format("%.2f V",m.volts):"--");
                rows.row(127,30,false,icons::Temperature,tr("Temperature"),m.temperature?(us?format("%.1f F",m.celsius*1.8+32):format("%.1f C",m.celsius)):"--");
                rows.row(157,30,false,icons::Humidity,tr("Humidity"),m.humidity?format("%.0f %%",m.percent):"--");
                rows.row(187,30,false,icons::Speed,tr("Pressure"),m.pressure?(us?format("%.2f inHg",m.hpa*.02952998):format("%.1f hPa",m.hpa)):"--");
            }
        }
        rows.footer("Back","Map",self?"Up / Dn":"U Options","Close");
    } else if (page == Page::Setup && setup)
        setup->draw(rows);
    else if (instrument())
        instrumentPanel(rows, s);
    else if (page == Page::Work)
        meshwork::draw(rows);
    else
        list(rows, s);
    activeRow = f.selected;
    rowHeight = f.rowHeight;
    rowTop = f.rowTop;
    for (unsigned i = 0; i < rowIcons.size(); ++i)
        if (previousIcons[i].data() != rowIcons[i].data() || previousIcons[i].size() != rowIcons[i].size())
            f.count = 1;
    rows.finish();
    return f.heading && present(f, s);
}
