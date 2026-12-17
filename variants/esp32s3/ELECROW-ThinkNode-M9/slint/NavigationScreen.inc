uint32_t requestPainted = 0;
void paintRequest()
{
    requestPainted = ticks();
    const bool waiting = mesh.nodeRequest.state(requestPainted) == RequestState::Waiting;
    profile_art::Picture{}.paint(*display.data(), profile_art::Scene::Request, (requestPainted / 200) % 12,
                                 mesh.nodeRequest.state(requestPainted) == RequestState::Received, waiting);
}
bool mapFromAtlas() const
{
    for (unsigned i = depth; i; --i) {
        if (stack[i - 1].page == Page::Atlas)
            return true;
        if (stack[i - 1].page == Page::Map)
            return false;
    }
    return false;
}

void beginPositionEdit()
{
    auto &view = homeView();
    if (!view.ready())
        return notify("Position unavailable");
    const auto center = Place::at(view.origin(), view.zoom());
    const auto old = mesh.fixedPosition();
    positionFields = {format("%.7f", center.lat / 1e7), format("%.7f", center.lon / 1e7),
                      old.hasAltitude ? std::to_string(old.altitude) : std::string{}};
    positionEditor.set(positionFields[0]);
    positionConfirm = false;
    push(Page::PositionEdit);
}

bool editedPosition(Place &place) const
{
    place.zoom = homeViewZoom();
    if (!parseCoordinate(positionFields[0], 90, place.lat) || !parseCoordinate(positionFields[1], 180, place.lon) ||
        (!place.lat && !place.lon))
        return false;
    place.hasAltitude = !positionFields[2].empty();
    return !place.hasAltitude || parseAltitude(positionFields[2], place.altitude);
}

int homeViewZoom() const
{
    return mapFromAtlas() ? atlas.view.zoom() : mesh.mapView().zoom();
}

void startNodeRequest(RequestKind kind)
{
    if (!find(selectedNode))
        return notify("Node no longer available");
    if (mesh.nodeRequest.state(ticks()) == RequestState::Waiting)
        return notify("Request already pending");
    const auto request = mesh.requestNode(selectedNode, kind);
    if (!request || !mesh.nodeRequest.start(selectedNode, request, kind, ticks()))
        return notify("Request unavailable");
    push(Page::NodeRequest);
}

bool navigationKey(Key key)
{
    const auto code = key.code;
    const auto page = cursor.page;
    if (page == Page::NodeActions) {
        if (code == Escape || code == Left) {
            back();
        } else if (code == Up || code == Down) {
            cursor.index = (cursor.index + (code == Up ? 5 : 1)) % 6;
        } else if (code == Enter || code == Right) {
            if (cursor.index == 5) {
                if (mesh.status().locked)
                    return notify("Settings locked"), true;
                setup.reset(new (std::nothrow) Setup(mesh));
                if (!setup || !setup->trustPeer(selectedNode))
                    return notify("Not enough memory"), true;
                push(Page::Setup);
            } else if (cursor.index < 2)
                startNodeRequest(cursor.index ? RequestKind::Sensors : RequestKind::Position);
            else if (cursor.index == 2) {
                if (!mesh.perform(DeviceOp::Favorite, selectedNode))
                    notify("Favorite unavailable");
                else
                    notify("Saved");
            } else {
                confirmNodeOp = cursor.index == 3 ? DeviceOp::Ignore : DeviceOp::RemoveNode;
                push(Page::NodeConfirm);
            }
        }
        return true;
    }
    if (page == Page::NodeConfirm) {
        if (code == Escape || code == Left)
            back();
        else if (code == Enter && key.held) {
            const bool ok = mesh.perform(confirmNodeOp, selectedNode);
            back();
            if (cursor.page == Page::NodeActions)
                back();
            if (ok && (cursor.page == Page::Detail || cursor.page == Page::Sensors))
                back();
            notify(ok ? "Saved" : "Operation failed");
        }
        return true;
    }
    if (page == Page::NodeRequest) {
        if (code == Escape || code == Left || code == Enter)
            back();
        return true;
    }
    if (page == Page::Ignored) {
        const unsigned n = mesh.ignoredCount();
        if (code == Escape || code == Left)
            back();
        else if (n && (code == Up || code == Down))
            cursor.index = (cursor.index + (code == Up ? n - 1 : 1)) % n;
        else if (n && (code == Enter || code == Right)) {
            const auto node = mesh.ignoredAt(cursor.index);
            if (!node.id || !mesh.perform(DeviceOp::Unignore, node.id))
                notify("Operation failed");
            else
                notify("Unignored");
        }
        return true;
    }
    if (page == Page::Waypoints) {
        const unsigned n = mesh.waypointCount();
        if (code == Escape || code == Left)
            back();
        else if (n && (code == Up || code == Down))
            cursor.index = (cursor.index + (code == Up ? n - 1 : 1)) % n;
        else if (n && (code == Enter || code == Right)) {
            const auto point = mesh.waypointAt(cursor.index);
            if (code == Right)
                openWaypointCard(point);
            else
                focusWaypoint(point, false);
        }
        return true;
    }
    if (page != Page::PositionEdit)
        return false;
    if (code == Escape || code == Left) {
        if (positionConfirm)
            positionConfirm = false;
        else if (code == Left && cursor.index < 3)
            positionEditor.left();
        else
            back();
        return true;
    }
    if (positionConfirm) {
        if (code == Enter && key.held) {
            Place place;
            if (!editedPosition(place) || !mesh.setFixed(place))
                return notify("Not saved / check value"), true;
            const bool overview = mapFromAtlas();
            auto &view = overview ? atlas.view : mesh.mapView();
            waypointSelected = false;
            view.focus(geo::project(place.lat, place.lon));
            if (overview)
                atlas.target = mesh.status().own;
            else
                mapNode = 0;
            back();
            back();
            notify("Saved");
        }
        return true;
    }
    if (code == Up || code == Down || (code == Enter && cursor.index < 3)) {
        if (cursor.index < 3)
            positionFields[cursor.index] = positionEditor.text;
        cursor.index = (cursor.index + (code == Up ? 3 : 1)) % 4;
        if (cursor.index < 3)
            positionEditor.set(positionFields[cursor.index]);
    } else if (code == Enter && cursor.index == 3) {
        Place place;
        if (editedPosition(place))
            positionConfirm = true;
        else
            notify("Invalid coordinates or altitude");
    } else if (cursor.index < 3) {
        if (code == Backspace)
            positionEditor.erase();
        else if (code == Right)
            positionEditor.right();
        else if ((code >= '0' && code <= '9') || code == '-' || code == '+' || code == '.')
            positionEditor.insert(std::string(1, char(code)));
        positionFields[cursor.index] = positionEditor.text;
    }
    return true;
}

bool navigationPanel(slint::ListFrame &rows, const Status &s)
{
    const auto page = cursor.page;
    if (page == Page::NodeActions) {
        rows.title(tr("Node actions"), name(selectedNode));
        const auto *node = find(selectedNode);
        const char *labels[] = {"Request position", "Request sensors", node && node->favorite ? "Remove favorite" : "Favorite",
                                "Ignore node",      "Remove node",     "Invite trust"};
        const Icon glyphs[] = {profile_art::Pin, icons::Detector, icons::Node, icons::Alert, icons::Remove, icons::Key};
        for (unsigned i = 0; i < std::size(labels); ++i)
            rows.row(37 + 30 * i, 30, cursor.index == i, glyphs[i], tr(labels[i]));
        rows.footer("Back", "Up", "Down", "Select");
        return true;
    }
    if (page == Page::NodeConfirm) {
        rows.frame.mode = slint::Work;
        rows.title(tr(confirmNodeOp == DeviceOp::Ignore ? "Ignore node" : "Remove node"), name(selectedNode));
        rows.text(10, 58, 300, tr("This deletes related local messages."), 14, INK, Align::Center, 45);
        rows.text(10, 119, 300, tr("Hold Enter to confirm"), 14, INK, Align::Center);
        rows.footer("Cancel", "", "", "Hold OK");
        return true;
    }
    if (page == Page::NodeRequest) {
        const auto state = mesh.nodeRequest.state(ticks());
        const auto seconds = std::min(NodeRequest::timeout, uint32_t(ticks() - mesh.nodeRequest.started)) / 1000;
        const bool position = mesh.nodeRequest.kind == RequestKind::Position;
        rows.title(tr(position ? "Request position" : "Request sensors"), name(mesh.nodeRequest.peer));
        const char *phase = state == RequestState::Waiting    ? "Waiting"
                            : state == RequestState::Received ? "Received"
                                                              : "Timed out";
        rows.box(6, 37, 308, 56, INK, 7);
        rows.box(120, 45, 1, 40, AMBER);
        rows.text(129, 40, 179, tr(phase), 20, AMBER);
        rows.text(129, 68, 179, name(mesh.nodeRequest.peer), 14, AMBER);
        const auto *node = find(mesh.nodeRequest.peer);
        rows.row(99, 34, true, profile_art::Clock, tr("Timeout"), format("%us / %us", seconds, NodeRequest::timeout / 1000));
        rows.row(133, 34, false, profile_art::Hops, tr("Route"), node ? hops(node->hopsAway) : "--");
        if (position)
            rows.row(167, 34, false, profile_art::Pin, tr("Position age"), node ? age(s.now, node->position.timestamp) : "--");
        else
            rows.row(167, 34, false, icons::Detector, tr("Request sensors"), tr(phase));
        rows.footer("Back", "", "", "Close");
        return true;
    }
    if (page == Page::Ignored || page == Page::Waypoints) {
        const unsigned n = page == Page::Ignored ? mesh.ignoredCount() : mesh.waypointCount();
        rows.title(tr(page == Page::Ignored ? "Ignored nodes" : "Waypoints"), format("%u", n));
        if (!n)
            rows.empty(tr(page == Page::Ignored ? "No ignored nodes" : "No waypoints"), "");
        const unsigned first = cursor.index >= 5 ? cursor.index - 4 : 0;
        for (unsigned i = first; i < n && i < first + 5; ++i) {
            if (page == Page::Ignored) {
                const auto node = mesh.ignoredAt(i);
                rows.row(37 + 36 * (i - first), 36, cursor.index == i, icons::Node, shortName(node), node.user.long_name);
            } else {
                const auto point = mesh.waypointAt(i);
                const auto expiry = !point.expire ? std::string(tr("No expiry"))
                                    : !s.now      ? std::string(tr("Expiry unknown"))
                                    : point.expire <= s.now
                                        ? std::string(tr("Expired"))
                                        : format(tr("%um left"), unsigned((uint64_t(point.expire) - s.now + 59) / 60));
                rows.row(37 + 36 * (i - first), 36, cursor.index == i, icons::Map,
                         point.name.empty() ? format("#%u", point.id) : point.name, expiry,
                         point.located ? format("%.5f, %.5f", point.lat / 1e7, point.lon / 1e7) : tr("No coordinates"));
            }
        }
        if (page == Page::Ignored)
            rows.footer("Back", "Up", "Down", "Unignore");
        else
            rows.footer("Back", "Up / Dn", "> Details", "Map");
        return true;
    }
    if (page != Page::PositionEdit)
        return false;
    rows.title(tr("Fixed position"), tr("Degrees / meters"));
    if (positionConfirm) {
        rows.frame.mode = slint::Work;
        rows.text(10, 61, 300, tr("Share this fixed position with the mesh?"), 14, INK, Align::Center, 45);
        rows.text(10, 125, 300, tr("Hold Enter to confirm"), 14, INK, Align::Center);
        rows.footer("Cancel", "", "", "Hold OK");
        return true;
    }
    const char *labels[] = {"Latitude", "Longitude", "Altitude (m)", "Apply"};
    for (unsigned i = 0; i < 4; ++i) {
        auto value = i < 3 ? positionFields[i] : std::string{};
        if (i < 3 && cursor.index == i)
            value.insert(positionEditor.cursor, "|");
        rows.row(37 + 44 * i, 44, cursor.index == i, i == 2 ? icons::Peak : icons::Map, tr(labels[i]), value);
    }
    rows.footer("Back", "Up", "Down", "Next");
    return true;
}
