std::array<Icon, 6> rowIcons{};
int activeRow = -1;
int rowTop = 0, rowHeight = 0;

bool renderPage()
{
    rowIcons = {};
    const auto page = cursor.page;
    if (page == Page::Home || page == Page::Map || page == Page::Atlas)
        return renderSlint();
    if (!display.available())
        return false;
    const auto s = mesh.status();
    slint::Frame f{};
    f.buttons[0] = "Back";
    if (page == Page::Legend) {
        f.mode = slint::Chart;
        f.heading = "> Map legend";
        f.extra = "POI / Terrain";
        f.buttons[3] = "L Close";
        return present(f, s);
    }
    if (page == Page::Pin || page == Page::Info) {
        f.mode = slint::Reader;
        f.heading = page == Page::Pin ? "> Settings PIN" : tool == Action::Settings ? "> Device info" : "> Tools";
        const auto body = page == Page::Pin ? "PIN   " + std::string(pin.size(), '*') : mesh.info(tool);
        f.name = body.c_str();
        f.buttons[3] = page == Page::Pin ? "Unlock" : "Close";
        return present(f, s);
    }
    if (page == Page::Chat) {
        f.mode = slint::Chat;
        const auto *history = mesh.history(recipient);
        const size_t total = history ? history->size() : 0;
        const size_t end = total ? total - std::min(messageOffset, total - 1) : 0;
        const auto heading = (recipient < CHANNELS ? "> Channel / " : "> Chat / ") + name(recipient);
        const auto extra = format("%u / %u", unsigned(end), unsigned(total));
        f.heading = heading.c_str();
        f.extra = extra.c_str();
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
        const auto visible = draft.empty() ? std::string("Type a message...") : draftLine(draft, mesh.editor.cursor);
        const auto bytes = format("%u / 220", unsigned(draft.size()));
        f.name = visible.c_str();
        f.radio = bytes.c_str();
        f.buttons[1] = "Preset";
        f.buttons[2] = "Hold: Read";
        f.buttons[3] = "Send";
        return present(f, s);
    }
    if (page == Page::Reader) {
        f.mode = slint::Reader;
        const auto heading = "> " + name(recipient);
        const auto extra = format("%u / %u", unsigned(readPage + 1), unsigned(pages.size()));
        f.heading = heading.c_str();
        f.extra = extra.c_str();
        f.name = readPage < pages.size() ? pages[readPage].c_str() : "";
        f.buttons[1] = "Prev";
        f.buttons[2] = "Next";
        f.buttons[3] = "Close";
        return present(f, s);
    }
    if (page == Page::Detail) {
        f.mode = slint::Detail;
        f.heading = "> Node details";
        f.buttons[1] = "Map";
        f.buttons[2] = "> Route";
        f.buttons[3] = "Chat";
        const auto *node = find(selectedNode);
        if (!node) {
            f.name = "Node no longer available";
            return present(f, s);
        }
        const auto extra = age(s.now, node->lastHeard);
        const auto label = shortName(*node) + "   " + node->user.long_name;
        f.extra = extra.c_str();
        f.name = label.c_str();
        const auto items = metrics(s, *node);
        for (unsigned i = 0; i < items.size(); ++i) {
            f.titles[i] = METRICS[i];
            f.details[i] = items[i].c_str();
        }
        f.samples = samples;
        std::copy_n(signal.begin(), samples, f.signal);
        return present(f, s);
    }
    slint::ListFrame rows(f, rowIcons);
    if (page == Page::Work)
        meshwork::draw(rows);
    else
        list(rows, s);
    activeRow = f.selected;
    rowHeight = f.rowHeight;
    rowTop = f.rowTop;
    rows.finish();
    return f.heading && present(f, s);
}
