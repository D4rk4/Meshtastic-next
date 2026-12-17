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
        const auto bytes = format("%u / 220", unsigned(draft.size()));
        f.name = visible.c_str();
        f.radio = bytes.c_str();
        f.buttons[1] = tr("Preset");
        f.buttons[2] = tr("Hold: Read");
        f.buttons[3] = tr("Send");
        return present(f, s);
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
        f.heading = tr("> Node   /   Down sensors");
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
        const auto extra = age(s.now, node->lastHeard);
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
    if (page == Page::Find) {
        f.mode = slint::Work;
        rows.title(tr("Find nodes"), tr("Name + hops"));
        rows.box(8, 53, 304, 50, INK, 5);
        auto line = search.text;
        line.insert(search.cursor, "|");
        rows.text(16, 69, 285, line, 14, AMBER);
        rows.text(12, 118, 285, tr("Maximum hops"), 14, INK);
        rows.text(12, 147, 285,
                  cursor.index == 8 ? tr("Any distance") : cursor.index ? format(tr("%u hops"), cursor.index) : tr("Direct"),
                  20, INK);
        rows.footer("Cancel", "Up", "Down", "Apply");
    } else if (page == Page::Delete) {
        f.mode = slint::Work;
        rows.title(tr("Delete chat"), tr("Confirm"));
        rows.text(8, 57, 304, name(deleteId), 20, INK, Align::Center);
        rows.text(8, 110, 304, tr("Erase all local messages in this chat?"), 14, INK, Align::Center, 45);
        rows.text(8, 168, 304, tr("Hold Enter to delete"), 20, INK, Align::Center);
        rows.footer("Cancel", "", "", "Hold OK");
    } else if (page == Page::Sensors) {
        const auto *node = find(selectedNode);
        rows.title(node ? shortName(*node) : tr("Node unavailable"), node && node->favorite ? tr("Favorite") : tr("Telemetry"));
        if (node) {
            auto m = mesh.sensors(selectedNode);
            auto &pos = node->position;
            rows.row(37, 30, false, icons::Map, pos.hasCoordinates() ?
                     format("%.5f, %.5f", pos.latitude / 1e7, pos.longitude / 1e7) : tr("Position unavailable"));
            rows.row(67, 30, false, icons::Peak, tr("Altitude"), m.position ? format("%d m", m.altitude) : "--");
            rows.row(97, 30, false, icons::Power, tr("Voltage"), m.power ? format("%.2f V", m.volts) : "--");
            rows.row(127, 30, false, icons::Temperature, tr("Temperature"), m.temperature ? format("%.1f C", m.celsius) : "--");
            rows.row(157, 30, false, icons::Humidity, tr("Humidity"), m.humidity ? format("%.0f %%", m.percent) : "--");
            rows.row(187, 30, false, icons::Speed, tr("Pressure"), m.pressure ? format("%.1f hPa", m.hpa) : "--");
        }
        rows.footer("Back", "Map", "F Star", "Signal");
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
