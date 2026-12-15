// Included in Screen. Only the cooperative UI thread enters Slint.
slint::Display display;
geo::Atlas atlas;
uint32_t mapNode = 0;

void enterAtlas(uint32_t id)
{
    if (!display.available())
        return notify("Slint unavailable");
    const auto status = mesh.status();
    if (cursor.page == Page::Map) {
        if (!mesh.act(Action::Home))
            return notify("Cannot leave tiles");
        cursor.page = Page::Atlas;
    } else {
        push(Page::Atlas);
    }
    atlas = {};
    atlas.view.setZoom(status.zoom > 0 ? status.zoom : 13);
    if (!(id && atlas.focus(find(id))) && !atlas.focus(find(status.own)))
        atlas.next(mesh.nodes(), status.own);
}

void atlasKey(Key key)
{
    auto &view = atlas.view;
    const auto own = mesh.status().own;
    switch (key.code) {
    case 't':
    case 'T':
    case MAP_KEY:
        mapNode = atlas.target == own ? 0 : atlas.target;
        if (mesh.act(Action::Map, mapNode)) {
            cursor.page = Page::Map;
            zoom = false;
        } else {
            notify("Tiles unavailable");
        }
        break;
    case 'd':
    case 'D':
        if (!atlas.target || atlas.target == own || !find(atlas.target))
            return notify("N selects a peer");
        selectedNode = atlas.target;
        samples = 0;
        push(Page::Detail);
        break;
    case 'n':
    case 'N':
        if (!atlas.next(mesh.nodes(), own))
            notify("No peer positions");
        break;
    case 'c':
    case 'C':
        if (!atlas.focus(find(own)))
            notify("No local position");
        break;
    case Enter:
        atlas.zoomKeys = !atlas.zoomKeys;
        break;
    case Left:
    case Right:
        view.pan(key.code == Left ? -32 : 32, 0);
        break;
    case Up:
    case Down:
        if (atlas.zoomKeys)
            view.setZoom(view.zoom() + (key.code == Up ? 1 : -1));
        else
            view.pan(0, key.code == Up ? -32 : 32);
        break;
    case '+':
    case '=':
    case '-':
        view.setZoom(view.zoom() + (key.code == '-' ? -1 : 1));
        break;
    }
}

bool present(slint::Frame &f, const Status &s)
{
    char clock[12] = "--:--";
    if (s.now) {
        const time_t stamp = s.now;
        std::tm local{};
        if (localtime_r(&stamp, &local))
            strftime(clock, sizeof(clock), "%H:%M", &local);
    }
    const auto messages = format("MSG %u", s.unread);
    f.region = s.region ? s.region : "--";
    f.indicator = !s.tx ? "RX" : s.gps ? "GPS" : "";
    f.clock = clock;
    f.messages = messages.c_str();
    f.battery = s.battery ? s.battery : "--";
    f.batteryLevel = std::clamp(atoi(f.battery), 0, 100);
    f.charging = s.charging;
    f.notice = notice;
    return display.render(f);
}

bool renderSlint()
{
    const auto page = cursor.page;
    if ((page != Page::Home && page != Page::Map && page != Page::Atlas) || !display.available())
        return false;
    const auto s = mesh.status();
    slint::Frame f{};
    if (page == Page::Home) {
        f.mode = slint::Dashboard;
        f.heading = "> Meshtastic";
        f.extra = s.role;
        f.name = s.name && *s.name ? s.name : "ThinkNode M9";
        f.selected = static_cast<int32_t>(cursor.index);
        unsigned peers = 0, nearby = 0, channels = 0;
        const NodeRecord *last = nullptr;
        for (const auto &entry : mesh.nodes()) {
            const auto &node = entry.second;
            if (node.id == s.own)
                continue;
            ++peers;
            nearby += online(node, s.now);
            if (node.rssi && (!last || node.lastHeard > last->lastHeard))
                last = &node;
        }
        for (unsigned i = 0; i < CHANNELS; ++i)
            channels += mesh.channelName(i) != nullptr;
        const auto radio = value(s.preset) + (last ? format("   %d dBm   SNR %.1f", last->rssi, last->snr) : "   No signal");
        f.radio = radio.c_str();
        const auto *self = find(s.own);
        const std::string info[] = {s.locked ? "Locked" : meshwork::summary(),
                                    s.restored ? format("%u new", s.unread) : "Syncing",
                                    format("%u / %u online", nearby, peers), format("%u / 8", channels),
                                    !s.gps ? "GPS off" : self && self->position.satellites
                                        ? format("%u sats", self->position.satellites) : "GPS",
                                    s.locked ? "Locked" : "Tools"};
        static_assert(std::size(MENU) == std::size(f.titles) && std::size(info) == std::size(MENU));
        for (unsigned i = 0; i < std::size(MENU); ++i) {
            f.titles[i] = MENU[i];
            f.details[i] = info[i].c_str();
        }
        f.buttons[0] = "Chats";
        f.buttons[1] = "M Map";
        f.buttons[2] = "Preset";
        f.buttons[3] = "Open";
        return present(f, s);
    }
    f.buttons[0] = "Esc Back";
    if (page == Page::Map) {
        f.mode = slint::Tiles;
        const auto *node = find(mapNode ? mapNode : s.own);
        const bool moving = node && node->motion.moving(ticks(), node->id == s.own);
        const bool stopped = node && node->motion.stopped && node->motion.fresh(ticks(), node->id == s.own);
        auto heading = node && (mapNode || moving || stopped)
                                 ? format("> %s  Z%d / %s", node->id == s.own ? "M9" : shortName(*node).c_str(),
                                          s.zoom, zoom ? "Zoom" : "Pan")
                                 : std::string(mesh.mapTitle());
        if (moving && node->id == s.own && display.roadIndex() && mesh.mapView()) {
            const auto &view = *mesh.mapView();
            const auto p = view.pixel(geo::project(node->position.latitude, node->position.longitude));
            if (const char *road = display.roadIndex()->nearest(p, node->motion.course, view.metersPerPixel())) {
                static constexpr const char *directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
                heading = format("%s on %s", directions[((node->motion.course + 22) / 45) % 8], road);
            }
        }
        f.heading = heading.c_str();
        const auto extra = moving ? format("%s%03d°  %u km/h", node->motion.estimated ? "~" : "",
                                          int(node->motion.course), unsigned(node->motion.speed))
                           : stopped ? std::string("Stopped")
                           : mapNode && node ? age(s.now, node->lastHeard)
                                             : format("Z%d / %s", s.zoom, zoom ? "Zoom" : "Pan");
        f.extra = extra.c_str();
        f.buttons[1] = "N Fleet";
        f.buttons[2] = "T Nodes";
        f.buttons[3] = zoom ? "Enter Pan" : "L Legend";
        return present(f, s);
    }
    f.mode = slint::Atlas;
    f.heading = "> Map / Nodes";
    if (!atlas.view.ready() && !atlas.focus(find(s.own)))
        atlas.next(mesh.nodes(), s.own);
    const auto *peer = find(atlas.target);
    if (!peer || !geo::Atlas::located(*peer)) {
        atlas.target = 0;
        peer = nullptr;
    }
    const unsigned visible = atlas.markers(mesh.nodes(), s.own, f);
    f.gridX = atlas.view.gridX();
    f.gridY = atlas.view.gridY();
    const auto extra = format("Z%d %s  %u/%u", atlas.view.zoom(), atlas.zoomKeys ? "Zoom" : "Pan", f.count, visible);
    f.extra = extra.c_str();
    const double m = atlas.view.metersPerPixel() * 32;
    const auto scale = m >= 1000 ? format("%.1f km", m / 1000) : format("%.0f m", m);
    f.radio = scale.c_str();
    const auto label = !peer ? (visible ? "N selects a peer" : "No positions in view")
                       : peer->id == s.own ? "Me / " + shortName(*peer)
                                           : shortName(*peer) + "   " + distance(find(s.own), *peer) + "   " + age(s.now, peer->lastHeard);
    f.name = label.c_str();
    f.buttons[1] = "N Next";
    f.buttons[2] = "D Details";
    f.buttons[3] = "T Map";
    return present(f, s);
}
