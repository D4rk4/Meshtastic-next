void editFind(Key key)
{
    const auto code = key.code;
    if (code == Escape)
        return back();
    if (code == Enter) {
        if (!cursor.index)
            editing.name = search.text;
        if (commitFilter(editing))
            applyFilters();
        return;
    }
    if (code == Down || code == Up) {
        cursor.index = (cursor.index + (code == Down ? 1 : 5)) % 6;
        if (cursor.index == 5 || !cursor.index)
            search.set(cursor.index == 5 ? editing.mark : editing.name);
        return;
    }
    if (cursor.index == 0 || cursor.index == 5) {
        if (code == Backspace) {
            if (key.held)
                search.set("");
            else
                search.erase();
        } else if (code == Left)
            search.left();
        else if (code == Right)
            search.right();
        else if (code == Diacritic && search.text.size() < 15)
            search.rotate();
        else if (code >= 32 && code < 127 && search.text.size() < 15)
            search.insert(std::string(1, char(code)));
        if (cursor.index == 5)
            editing.mark = search.text;
        else
            editing.name = search.text;
        return;
    }
    if (code != Right && code != Left && code != ' ')
        return;
    const int d = code == Left ? -1 : 1;
    switch (cursor.index) {
    case 1:
        editing.channel = (int(editing.channel) + d + 9) % 9;
        break;
    case 2: {
        const int current = (editing.flags & Criteria::direct) ? 7 : editing.hops ? editing.hops + 7 : 0;
        const int next = (current + d + 15) % 15;
        editing.flags &= ~Criteria::direct;
        if (next == 7)
            editing.flags |= Criteria::direct;
        editing.hops = next ? next - 7 : 0;
        break;
    }
    case 3:
        editing.known = !editing.known;
        break;
    case 4:
        editing.highlight = (int(editing.highlight) + 16 + d) % 16;
        break;
    default:
        break;
    }
}

void findPanel(slint::ListFrame &rows) const
{
    rows.title(tr("More filters"), "N   /   !name");
    auto line = search.text;
    line.insert(search.cursor, "|");
    const auto limit = (editing.flags & Criteria::direct) ? std::string(tr("Direct"))
                       : editing.hops ? format("%s %d", editing.hops > 0 ? ">=" : "<=", std::abs(editing.hops))
                                      : std::string(tr("Any distance"));
    std::string mark;
    static constexpr const char *names[] = {"Chat", "GPS", "Tel", "IAQ"};
    for (unsigned i = 0; i < 4; ++i)
        if (editing.highlight & (1u << i))
            mark += (mark.empty() ? "" : "+") + std::string(names[i]);
    rows.row(37, 30, cursor.index == 0, icons::Keyboard, tr("Name / !exclude"), cursor.index == 0 ? line : editing.name);
    rows.row(67, 30, cursor.index == 1, icons::Channel, tr("Channel"),
             editing.channel ? format("CH %u", editing.channel - 1) : tr("Any channel"));
    rows.row(97, 30, cursor.index == 2, icons::Network, tr("Route"), limit);
    rows.row(127, 30, cursor.index == 3, icons::Node, tr("Hide unknown"), tr(editing.known ? "On" : "Off"));
    rows.row(157, 30, cursor.index == 4, icons::Star, tr("Highlight"), mark.empty() ? tr("Off") : mark);
    rows.row(187, 30, cursor.index == 5, icons::Owner, tr("Name to highlight"), cursor.index == 5 ? line : editing.mark);
    rows.footer("Cancel", "Up / Dn", "<  >", "Apply");
}

geo::View &homeView()
{
    return mapFromAtlas() ? atlas.view : mesh.mapView();
}

void mapHomeKey(Key key)
{
    if (key.code == Escape || key.code == Left) {
        if (fixedConfirm)
            fixedConfirm = false;
        else
            back();
        return;
    }
    if (!fixedConfirm && (key.code == Up || key.code == Down))
        cursor.index = (cursor.index + (key.code == Up ? 4 : 1)) % 5;
    if (key.code != Enter)
        return;
    const bool overview = mapFromAtlas();
    auto &view = homeView();
    if (cursor.index == 4)
        return push(Page::Waypoints);
    if (cursor.index == 3)
        return beginPositionEdit();
    if (!cursor.index) {
        const auto place = mesh.homePosition();
        if (!place.valid())
            return notify("Unavailable");
        view.setZoom(place.zoom);
        view.focus(geo::project(place.lat, place.lon));
        if (overview)
            atlas.target = 0;
        else
            mapNode = 0;
        return back();
    }
    if (mesh.status().locked)
        return notify("Settings locked");
    if (!view.ready())
        return notify("Position unavailable");
    auto place = Place::at(view.origin(), view.zoom());
    if (cursor.index == 1) {
        if (!mesh.saveHome(place))
            return notify("Not saved / check value");
        return notify("Saved");
    }
    if (!fixedConfirm) {
        fixedConfirm = true;
        return;
    }
    if (!key.held)
        return;
    fixedConfirm = false;
    const bool remove = mesh.fixed();
    if (!mesh.setFixed(remove ? Place{} : place))
        return notify("Not saved / check value");
    waypointSelected = false;
    if (overview)
        atlas.target = mesh.status().own;
    else
        mapNode = 0;
    if (remove)
        view.follow();
    else
        view.focus(view.origin());
    back();
    notify("Saved");
}

void mapHomePanel(slint::ListFrame &rows)
{
    auto &view = homeView();
    auto place = Place::at(view.origin(), view.zoom());
    const auto saved = mesh.homePosition();
    rows.title(tr("Map home"), format("Z%d", view.zoom()));
    if (fixedConfirm) {
        rows.frame.mode = slint::Work;
        rows.text(12, 46, 296, format("%.5f   %.5f", place.lat / 1e7, place.lon / 1e7), 14, INK, Align::Center);
        rows.text(12, 78, 296,
                  tr(mesh.fixed() ? "Use GPS again?"
                                  : "Use map center as your fixed position? This changes the position shared with the mesh."),
                  14, INK, Align::Start, 80);
        rows.text(12, 172, 296, tr("Hold Enter to confirm"), 14, INK, Align::Center);
        rows.footer("Cancel", "", "", "Hold OK");
        return;
    }
    rows.row(37, 36, cursor.index == 0, icons::Map, tr("Go home"), saved.valid() ? format("Z%d", saved.zoom) : "--",
             saved.valid() ? format("%.5f   %.5f", saved.lat / 1e7, saved.lon / 1e7) : tr("None"));
    rows.row(73, 36, cursor.index == 1, icons::Star, tr("Save center"), "",
             view.ready() ? format("%.5f   %.5f", place.lat / 1e7, place.lon / 1e7) : "--");
    rows.row(109, 36, cursor.index == 2, icons::Detector, tr("Fixed position"), tr(mesh.fixed() ? "On" : "Off"), "GPS");
    rows.row(145, 36, cursor.index == 3, icons::Keyboard, tr("Edit position"));
    rows.row(181, 36, cursor.index == 4, icons::Map, tr("Waypoints"), format("%u", mesh.waypointCount()));
    rows.footer("Back", "Up", "Down", "Select");
}
