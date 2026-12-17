// Included in Screen. Only the cooperative UI thread enters Slint.
slint::Display display;
geo::Atlas atlas;
uint32_t mapNode = 0;


bool trackSelf(geo::View &view, const Status &s)
{
    if (!view.following() || !s.gps || !s.localFix)
        return false;
    const auto *node = find(s.own);
    if (!node || !geo::Atlas::located(*node))
        return false;
    view.fix(geo::project(node->position.latitude, node->position.longitude));
    return true;
}

void resumeFollow(geo::View &view)
{
    view.follow();
    notify(trackSelf(view, mesh.status()) ? "C  /  Follow GPS" : "Waiting for GPS fix");
}

void moveMap(geo::View &view, bool &zoomKeys, uint32_t code)
{
    const bool tracking = view.following();
    switch (code) {
    case Enter:
        zoomKeys = !zoomKeys;
        break;
    case Left:
    case Right:
        view.pan(code == Left ? -32 : 32, 0);
        break;
    case Up:
    case Down:
        if (zoomKeys)
            view.setZoom(view.zoom() + (code == Up ? 1 : -1));
        else
            view.pan(0, code == Up ? -32 : 32);
        break;
    case '+':
    case '=':
    case '-':
        view.setZoom(view.zoom() + (code == '-' ? -1 : 1));
        break;
    }
    if (tracking && !view.following())
        notify("Manual pan  /  C to follow");
}

void enterAtlas(uint32_t id)
{
    if (!display.available())
        return notify("Slint unavailable");
    const auto status = mesh.status();
    const bool fromMap = cursor.page == Page::Map;
    if (fromMap) {
        if (!mesh.act(Action::Home))
            return notify("Cannot leave map");
        cursor.page = Page::Atlas;
    } else {
        push(Page::Atlas);
    }
    atlas = {};
    atlas.view.setZoom(status.zoom > 0 ? status.zoom : 13);
    if (id && id != status.own && atlas.focus(find(id)))
        return;
    if (fromMap && !mesh.mapView().following() && mesh.mapView().ready()) {
        atlas.view.focus(mesh.mapView().origin());
        atlas.target = status.own;
        return;
    }
    if (!atlas.focus(find(status.own)))
        atlas.next(mesh.nodes(), status.own,[&](const auto &n){return mapVisible(n);});
    atlas.view.follow();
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
            auto &camera = mesh.mapView();
            camera.setZoom(view.zoom());
            if (view.following()) {
                camera.follow();
                mapNode = 0;
            } else if (view.ready()) {
                camera.focus(view.origin());
            }
            cursor.page = Page::Map;
            zoom = false;
        } else {
            notify("No map / check LittleFS or SD");
        }
        break;
    case 'd':
    case 'D':
        if (!atlas.target || atlas.target == own || !find(atlas.target))
            return notify(tr("N selects a peer"));
        selectedNode = atlas.target;
        samples = 0;
        push(Page::Detail);
        break;
    case 'n':
    case 'N':
        if (!atlas.next(mesh.nodes(), own,[&](const auto &n){return mapVisible(n);}))
            notify("No peer positions");
        break;
    case 'c':
    case 'C':
        atlas.target = own;
        resumeFollow(view);
        break;
    default:
        moveMap(view, atlas.zoomKeys, key.code);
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
    const auto incoming=bannerText();
    f.notice = !incoming.empty()?incoming.c_str():notice;
    f.bars=tools::freshSignal(mesh.lastRadio.valid,mesh.lastRadio.at,ticks()) ?
        std::max(1u,(tools::signalPercent(mesh.lastRadio.rssi,mesh.lastRadio.snr)+19)/20) : 0;
    f.language = unsigned(language());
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
        const auto *last=tools::freshSignal(mesh.lastRadio.valid,mesh.lastRadio.at,ticks())?&mesh.lastRadio:nullptr;
        for (const auto &entry : mesh.nodes()) {
            const auto &node = entry.second;
            if (node.id == s.own)
                continue;
            ++peers;
            nearby += online(node, s.now);

        }
        for (unsigned i = 0; i < CHANNELS; ++i)
            channels += mesh.channelName(i) != nullptr;

        const auto radio = value(s.preset) + (last ? format("   %d dBm   SNR %.1f", last->rssi, last->snr) : std::string("   ") + tr("No signal"));
        f.radio = radio.c_str();
        const auto *self = find(s.own);
        const std::string info[] = {s.locked ? tr("Locked") : tr(meshwork::summary()),
                                    s.restored ? format(tr("%u new"), s.unread) : tr("Syncing"),
                                    format(tr("%u / %u online"), nearby, peers), format("%u / 8", channels),
                                    !s.gps ? tr("GPS off") : self && self->position.satellites
                                        ? format(tr("%u sats"), self->position.satellites) : "GPS",
                                    s.locked ? tr("Locked") : tr("Tools")};
        static_assert(std::size(MENU) == std::size(f.titles) && std::size(info) == std::size(MENU));
        for (unsigned i = 0; i < std::size(MENU); ++i) {
            f.titles[i] = tr(MENU[i]);
            f.details[i] = info[i].c_str();
        }
        f.buttons[0] = tr("Chats");
        f.buttons[1] = tr("M Map");
        f.buttons[2] = tr("Preset");
        f.buttons[3] = tr("Open");
        return present(f, s);
    }
    f.buttons[0] = tr("Esc Back");
    if (page == Page::Map) {
        f.mode = slint::Chart;
        const bool following = mesh.mapView().following();
        const auto *node = find(mapNode ? mapNode : s.own);
        const auto *local = find(s.own);
        const bool fixed = s.gps && s.localFix && local && geo::Atlas::located(*local);
        f.buttons[0] = !following ? tr("C Follow") : fixed ? tr("Follow GPS") : tr("GPS wait");
        const bool moving = node && node->motion.moving(ticks(), node->id == s.own);
        const bool stopped = node && node->motion.stopped && node->motion.fresh(ticks(), node->id == s.own);
        auto heading = node && (mapNode || moving || stopped)
                                 ? format("> %s  Z%d / %s", node->id == s.own ? "M9" : shortName(*node).c_str(),
                                          s.zoom, zoom ? tr("Zoom") : following ? tr("Follow") : tr("Pan"))
                                 : std::string(mesh.mapTitle());
        if (moving && node->id == s.own && display.roadIndex()) {
            const auto &view = mesh.mapView();
            const auto p = view.pixel(geo::project(node->position.latitude, node->position.longitude));
            if (const char *road = display.roadIndex()->nearest(p, node->motion.course, view.metersPerPixel())) {
                static constexpr const char *directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
                heading = format("%s on %s", directions[((node->motion.course + 22) / 45) % 8], road);
            }
        }
        f.heading = heading.c_str();
        const auto extra = moving ? format(mesh.imperial() ? "%s%03d°  %u mph" : "%s%03d°  %u km/h", node->motion.estimated ? "~" : "",
                                          int(node->motion.course), unsigned(mesh.imperial()?std::lround(node->motion.speed*.621371):node->motion.speed))
                           : stopped ? std::string(tr("Stopped"))
                           : mapNode && node ? age(s.now, node->lastHeard)
                                             : format("Z%d / %s", s.zoom, zoom ? tr("Zoom") : following ? tr("Follow") : tr("Pan"));
        f.extra = extra.c_str();
        f.buttons[1] = tr("N Fleet");
        f.buttons[2] = tr("T Nodes");
        f.buttons[3] = zoom ? tr("Enter Pan") : tr("L Legend");
        return present(f, s);
    }
    f.mode = slint::Atlas;
    f.heading = tr("> Map / Nodes");
    if (trackSelf(atlas.view, s)) {
        atlas.target = s.own;
        f.buttons[0] = tr("Follow GPS");
    } else if (atlas.view.following()) {
        if (!atlas.view.ready() && atlas.next(mesh.nodes(), s.own,[&](const auto &n){return mapVisible(n);}))
            atlas.view.follow();
        f.buttons[0] = tr("GPS wait");
    } else {
        f.buttons[0] = tr("C Follow");
    }
    const auto *peer = find(atlas.target);
    if (!peer || !geo::Atlas::located(*peer)) {
        atlas.target = 0;
        peer = nullptr;
    }
    const unsigned visible = atlas.markers(mesh.nodes(), s.own, f,[&](const auto &n){return mapVisible(n);});
    f.gridX = atlas.view.gridX();
    f.gridY = atlas.view.gridY();
    const auto extra = format("Z%d %s  %u/%u", atlas.view.zoom(), atlas.zoomKeys ? tr("Zoom") : atlas.view.following() ? tr("Follow") : tr("Pan"), f.count, visible);
    f.extra = extra.c_str();
    const double m = atlas.view.metersPerPixel() * 32;
    const auto scale = m >= 1000 ? format("%.1f km", m / 1000) : format("%.0f m", m);
    f.radio = scale.c_str();
    const auto label = !peer ? (visible ? tr("N selects a peer") : tr("No positions in view"))
                       : peer->id == s.own ? "Me / " + shortName(*peer)
                                           : shortName(*peer) + "   " + distance(find(s.own), *peer) + "   " + age(s.now, peer->lastHeard);
    f.name = label.c_str();
    f.buttons[1] = tr("N Next");
    f.buttons[2] = tr("D Details");
    f.buttons[3] = tr("T Map");
    return present(f, s);
}
