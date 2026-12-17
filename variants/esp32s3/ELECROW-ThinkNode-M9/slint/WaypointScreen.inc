// The form only exists while editing or reviewing a waypoint. No list copy is kept on the MCU.
enum class WpPage { Mark, Text, Card, Info, Destination, Target, Confirm };
struct WpForm {
    Waypoint point;
    WpPage page = WpPage::Mark;
    WaypointAction action = WaypointAction::Save;
    unsigned row = 0, field = 0, lifetime = 0;
    uint32_t target = NO_ID;
    uint64_t revision = 0;
    std::string destination;
    Editor editor;
};
struct WpSymbol {
    uint32_t code;
    const char *label;
    Icon image;
};
static constexpr WpSymbol wpSymbols[] = {{0x1f4cd, "Pin", profile_art::Pin},  {0x26fa, "Camp", icons::Peak},
                                         {0x1f4a7, "Water", icons::Humidity}, {0x26a0, "Hazard", icons::Alert},
                                         {0x2b50, "Star", icons::Star},       {0x1f3c1, "Finish", icons::Check}};
static constexpr uint32_t wpSeconds[] = {0, 3600, 21600, 86400, 604800};
static constexpr const char *wpPeriods[] = {"No expiry", "1 h", "6 h", "24 h", "7 d"};
std::unique_ptr<WpForm> waypointForm;
uint32_t shownWaypoint = 0;
unsigned waypointPhase = 0;
int32_t waypointLat = 0, waypointLon = 0;

static unsigned symbolIndex(uint32_t code)
{
    for (unsigned i = 0; i < std::size(wpSymbols); ++i)
        if (wpSymbols[i].code == code)
            return i;
    return 0;
}
static std::string pointName(const Waypoint &wp)
{
    return wp.name.empty() ? format("WP #%u", wp.id) : wp.name;
}
bool usable(const Waypoint &wp) const
{
    return wp.id && wp.located && geo::valid(wp.lat, wp.lon) && (!wp.expire || wp.expire > mesh.status().now);
}
bool waypointNoticeVisible() const
{
    const auto &n = mesh.waypointNotice;
    return n.id && elapsed(n.at) < 8000 && !mesh.status().locked && !mesh.banner.visible(ticks()) &&
           (cursor.page == Page::Home || cursor.page == Page::Map || cursor.page == Page::Atlas);
}
bool refreshWaypointNotice()
{
    const uint32_t id = waypointNoticeVisible() ? mesh.waypointNotice.id : 0;
    const unsigned phase = id ? std::min<uint32_t>(6, elapsed(mesh.waypointNotice.at) / 200) : 0;
    const bool changed = id != shownWaypoint || phase != waypointPhase;
    waypointPhase = phase;
    shownWaypoint = id;
    return changed;
}
std::string waypointBanner() const
{
    if (!shownWaypoint || !waypointNoticeVisible())
        return {};
    const auto wp = mesh.waypointById(shownWaypoint);
    if (!usable(wp))
        return {};
    return std::string(waypointPhase % 2 ? ">> " : "> ") + tr("Map: Show") + "   " + pointName(wp) + " / " +
           name(mesh.waypointNotice.sender);
}
std::string pointRange(int32_t lat, int32_t lon, const Status &s) const
{
    const auto *own = find(s.own);
    waypoint::Measurement m;
    if (!s.gps || !s.localFix || !own || !geo::valid(own->position.latitude, own->position.longitude) ||
        !waypoint::measure(own->position.latitude, own->position.longitude, lat, lon, m))
        return tr("GPS wait");
    if (m.distanceMeters < 1)
        return tr("At waypoint");
    const auto range = mesh.imperial() ? (m.distanceMeters < 161 ? format("%.0f ft", m.distanceMeters * 3.28084)
                                                                 : format("%.1f mi", m.distanceMeters / 1609.344))
                                       : (m.distanceMeters < 1000 ? format("%.0f m", m.distanceMeters)
                                                                  : format("%.1f km", m.distanceMeters / 1000));
    return range + format("  %03u°", unsigned(std::lround(m.bearingDegrees)) % 360);
}
std::string waypointRange(const Status &s) const
{
    return pointRange(waypointLat, waypointLon, s);
}

void checkSelectedWaypoint()
{
    const auto wp = mesh.waypointById(waypointId);
    if (!usable(wp) || wp.lat != waypointLat || wp.lon != waypointLon) {
        waypointSelected = guiding = false;
        notify("Waypoint changed");
    }
}
void focusWaypoint(Waypoint wp, bool navigate)
{
    if (!usable(wp))
        return notify("No coordinates");
    while (cursor.page == Page::WaypointPanel || cursor.page == Page::Waypoints || cursor.page == Page::MapHome)
        back();
    if (cursor.page != Page::Map && cursor.page != Page::Atlas)
        return;
    auto &view = cursor.page == Page::Atlas ? atlas.view : mesh.mapView();
    waypointId = wp.id;
    waypointLat = wp.lat;
    waypointLon = wp.lon;
    waypointPoint = geo::project(wp.lat, wp.lon);
    waypointName = pointName(wp);
    waypointSelected = true;
    guiding = navigate;
    mapNode = atlas.target = 0;
    if (guiding) {
        view.follow();
        if (!trackSelf(view, mesh.status()))
            notify("Waiting for GPS fix");
    } else {
        view.focus(waypointPoint);
    }
    if (mesh.waypointNotice.id == wp.id)
        mesh.waypointNotice = {};
}

void openWaypointCard(Waypoint point)
{
    if (mesh.status().locked)
        return notify("Settings locked");
    if (!point.id)
        return notify("Waypoint changed");
    waypointForm.reset(new (std::nothrow) WpForm);
    if (!waypointForm)
        return notify("Not enough memory");
    waypointForm->page = WpPage::Card;
    waypointForm->point = std::move(point);
    push(Page::WaypointPanel);
}
void markWaypoint()
{
    if (mesh.status().locked)
        return notify("Settings locked");
    const auto &view = cursor.page == Page::Atlas ? atlas.view : mesh.mapView();
    if (!view.ready())
        return notify("No coordinates");
    const auto pos = waypoint::coordinates(view.origin());
    waypointForm.reset(new (std::nothrow) WpForm);
    if (!waypointForm)
        return notify("Not enough memory");
    auto &wp = waypointForm->point;
    wp.lat = pos.latitude;
    wp.lon = pos.longitude;
    wp.located = true;
    wp.icon = wpSymbols[0].code;
    push(Page::WaypointPanel);
}

void chooseDestination(WpForm &f, bool reverse)
{
    const auto own = mesh.status().own;
    const auto &peers = mesh.nodes();
    const bool channel = f.action == WaypointAction::Channel;
    auto it = peers.find(f.target);
    for (size_t i = 0; i < (channel ? CHANNELS : peers.size()); ++i) {
        if (channel) {
            if (f.target == NO_ID)
                f.target = reverse ? CHANNELS - 1 : 0;
            else
                f.target = (f.target + (reverse ? CHANNELS - 1 : 1)) % CHANNELS;
            if (mesh.channelName(f.target))
                return;
        } else {
            if (reverse) {
                if (it == peers.begin())
                    it = peers.end();
                --it;
            } else if (it == peers.end() || ++it == peers.end())
                it = peers.begin();
            const auto &node = it->second;
            if (node.id != own && node.id >= CHANNELS && node.hasKey && !node.hasBadKey && !node.unmessagable) {
                f.target = node.id;
                return;
            }
        }
    }
    f.target = NO_ID;
}

void waypointCommit(WpForm &f)
{
    const auto action = f.action;
    if (f.point.id && mesh.waypointById(f.point.id) != f.point)
        return notify("Waypoint changed");
    if (action == WaypointAction::Channel || action == WaypointAction::Direct) {
        if (!f.revision || mesh.waypointDestinationRevision(action, f.target) != f.revision)
            return notify("Recipient changed");
    }
    const char *error = mesh.waypointAction(action, f.point, f.target, wpSeconds[f.lifetime], f.revision);
    if (error)
        return notify(error);
    if (action == WaypointAction::Save) {
        const auto saved = mesh.waypointById(mesh.lastWaypointId);
        if (usable(saved))
            focusWaypoint(saved, false);
        else
            back();
        return notify("Saved locally");
    }
    if (action == WaypointAction::Delete && f.point.id == waypointId)
        waypointSelected = guiding = false;
    back();
    notify(action == WaypointAction::Delete ? "Deleted locally" : "Waypoint queued");
}

void editWaypoint(WpForm &f, uint32_t code)
{
    const auto limit = f.field ? 99u : 29u;
    if (code == Escape || code == Enter) {
        if (code == Enter)
            (f.field ? f.point.description : f.point.name) = f.editor.text;
        f.page = WpPage::Mark;
        return;
    }
    if (code == Diacritic)
        russian = !russian;
    else if (code == Backspace)
        f.editor.erase();
    else if (code == Left)
        f.editor.left();
    else if (code == Right)
        f.editor.right();
    else if (code >= 32 && code < 127) {
        auto glyph = typedKey(code, russian);
        if (f.editor.text.size() + glyph.size() > limit || !f.editor.insert(glyph))
            notify("Text too long");
    }
}

void markKey(WpForm &f, uint32_t code)
{
    if (code == Escape)
        return back();
    if (code == Up || code == Down)
        f.row = (f.row + (code == Up ? 4 : 1)) % 5;
    if (code != Enter && code != Right && code != Left)
        return;
    if (f.row < 2 && code != Left) {
        f.page = WpPage::Text;
        f.field = f.row;
        f.editor.set(f.row ? f.point.description : f.point.name);
    } else if (f.row == 2) {
        const auto n = std::size(wpSymbols);
        f.point.icon = wpSymbols[(symbolIndex(f.point.icon) + (code == Left ? n - 1 : 1)) % n].code;
    } else if (f.row == 3) {
        const auto n = std::size(wpSeconds);
        f.lifetime = (f.lifetime + (code == Left ? n - 1 : 1)) % n;
    } else if (f.row == 4 && code != Left) {
        if (f.point.name.find_first_not_of(' ') == std::string::npos)
            return notify("Enter a name");
        f.page = WpPage::Destination;
        f.row = 0;
    }
}

void waypointFormKey(WpForm &f, Key key)
{
    const auto code = key.code;
    if (f.page == WpPage::Text)
        return editWaypoint(f, code);
    if (f.page == WpPage::Mark)
        return markKey(f, code);
    if (f.page == WpPage::Info) {
        if (code == Enter || code == Escape || code == Left)
            f.page = WpPage::Card;
        return;
    }
    if (code == Escape || code == Left) {
        switch (f.page) {
        case WpPage::Card:
            return back();
        case WpPage::Destination:
            f.page = f.point.id ? WpPage::Card : WpPage::Mark;
            f.row = f.point.id ? 2 : 4;
            break;
        case WpPage::Target:
            f.page = WpPage::Destination;
            break;
        case WpPage::Confirm:
            f.page = f.action == WaypointAction::Delete ? WpPage::Card
                     : f.action == WaypointAction::Save ? WpPage::Destination
                                                        : WpPage::Target;
            break;
        default:
            break;
        }
        return;
    }
    if (f.page == WpPage::Confirm) {
        if (code == Enter && key.held)
            waypointCommit(f);
        else if (code == Enter)
            notify("Hold Enter to confirm");
        return;
    }
    if (code == Up || code == Down) {
        if (f.page == WpPage::Target)
            return chooseDestination(f, code == Up);
        const unsigned n = f.page == WpPage::Card ? 5 : f.point.id ? 2 : 3;
        f.row = (f.row + (code == Up ? n - 1 : 1)) % n;
    }
    if (code != Enter && code != Right)
        return;
    if (f.page == WpPage::Card) {
        if (f.row < 2)
            return focusWaypoint(f.point, f.row == 1);
        if (f.row == 2) {
            f.page = WpPage::Destination;
            f.row = 0;
        } else if (f.row == 3) {
            f.action = WaypointAction::Delete;
            f.page = WpPage::Confirm;
        } else
            f.page = WpPage::Info;
    } else if (f.page == WpPage::Destination) {
        const auto index = f.row + (f.point.id ? 1 : 0);
        f.action = !index ? WaypointAction::Save : index == 1 ? WaypointAction::Channel : WaypointAction::Direct;
        f.target = NO_ID;
        f.revision = 0;
        if (!index)
            f.page = WpPage::Confirm;
        else {
            if (!mesh.status().tx)
                return notify("Radio TX disabled");
            chooseDestination(f, false);
            f.page = WpPage::Target;
        }
    } else if (f.page == WpPage::Target) {
        if (f.target == NO_ID)
            return notify("Recipient unavailable");
        f.revision = mesh.waypointDestinationRevision(f.action, f.target);
        if (!f.revision)
            return notify("Recipient unavailable");
        f.destination = name(f.target);
        f.page = WpPage::Confirm;
    }
}
bool waypointKey(Key key)
{
    if (cursor.page == Page::WaypointPanel) {
        if (waypointForm)
            waypointFormKey(*waypointForm, key);
        return true;
    }
    if (key.code == MAP_KEY && waypointNoticeVisible()) {
        auto wp = mesh.waypointById(mesh.waypointNotice.id);
        mesh.waypointNotice = {};
        if (!usable(wp))
            return notify("Waypoint changed"), true;
        if (cursor.page == Page::Home)
            openMap();
        focusWaypoint(wp, false);
        return true;
    }
    if (cursor.page != Page::Map && cursor.page != Page::Atlas)
        return false;
    if (key.code == Enter && key.held)
        return markWaypoint(), true;
    if (waypointSelected && (key.code == 'd' || key.code == 'D'))
        return openWaypointCard(mesh.waypointById(waypointId)), true;
    if (waypointSelected && guiding && (key.code == 'x' || key.code == 'X')) {
        guiding = waypointSelected = false;
        notify("Guidance stopped");
        return true;
    }
    return false;
}

std::string waypointExpiry(const WpForm &f, const Status &s) const
{
    if (!f.point.id)
        return tr(wpPeriods[f.lifetime]);
    if (!f.point.expire)
        return tr("No expiry");
    if (!s.now)
        return tr("Expiry unknown");
    return f.point.expire <= s.now ? tr("Expired")
                                   : format(tr("%um left"), unsigned((uint64_t(f.point.expire) - s.now + 59) / 60));
}
static std::string wpCoords(const Waypoint &p)
{
    return format("%.5f   %.5f", p.lat / 1e7, p.lon / 1e7);
}
void drawWaypointText(slint::ListFrame &ui, const WpForm &f) const
{
    const bool edit = f.page == WpPage::Text;
    ui.frame.mode = slint::Work;
    if (edit) {
        const auto limit = f.field ? 99u : 29u;
        ui.title(tr(f.field ? "Description" : "Waypoint name"),
                 format("%s   %u/%u", russian ? "RU" : "EN", unsigned(f.editor.text.size()), limit));
        auto text = f.editor.text;
        text.insert(f.editor.cursor, "|");
        ui.text(10, 48, 300, text, 14, INK, Align::Start, 130);
        ui.text(10, 192, 300, tr("Diacritic: RU / EN"), 12);
        ui.footer("Cancel", "< Cursor", "Cursor >", "Save");
    } else {
        ui.title(pointName(f.point), tr("Details"));
        ui.text(8, 42, 303, f.point.located ? wpCoords(f.point) : tr("No coordinates"), 14);
        ui.text(8, 67, 303, f.point.description.empty() ? tr("No description") : f.point.description, 14, INK, Align::Start, 102);
        ui.text(8, 177, 303, format("%s   !%08x", tr("Creator"), unsigned(f.point.owner)), 12);
        ui.text(8, 195, 303, waypointExpiry(f, mesh.status()), 12);
        ui.footer("Back", "", "", "Close");
    }
}
void drawWaypointPanel(slint::ListFrame &ui, const Status &s) const
{
    const auto &f = *waypointForm;
    const auto &point = f.point;
    if (f.page == WpPage::Text || f.page == WpPage::Info)
        return drawWaypointText(ui, f);
    const auto &sym = wpSymbols[symbolIndex(point.icon)];
    const bool isCard = f.page == WpPage::Card;
    const bool dm = f.action == WaypointAction::Direct;
    const bool local = f.action == WaypointAction::Save;
    const bool erase = f.action == WaypointAction::Delete;
    const auto title = f.page == WpPage::Mark          ? "Mark waypoint"
                       : isCard                        ? "Waypoint"
                       : f.page == WpPage::Destination ? (point.id ? "Forward copy" : "Save or send")
                       : f.page == WpPage::Target      ? (dm ? "Choose node" : "Choose channel")
                       : erase                         ? "Delete locally?"
                       : local                         ? "Save locally?"
                       : dm                            ? "Send to node?"
                                                       : "Send to channel?";
    ui.title(tr(title), f.page == WpPage::Confirm ? tr("Confirm") : waypointExpiry(f, s));
    ui.box(6, 37, 308, 54, INK, 6);
    ui.box(118, 44, 1, 39, AMBER);
    ui.text(125, 40, 182, point.name.empty() ? tr("New waypoint") : point.name, point.name.size() > 19 ? 14 : 20, AMBER);
    const auto subtitle = !point.located ? std::string(tr("No coordinates"))
                          : isCard       ? pointRange(point.lat, point.lon, s)
                                         : wpCoords(point);
    ui.text(125, 67, 184, subtitle, 14, AMBER);
    auto row = [&](unsigned i, Icon icon, const char *label, const std::string &detail = {}) {
        ui.row(94 + i * 25, 25, i == f.row, icon, tr(label), detail);
    };
    if (f.page == WpPage::Mark) {
        row(0, icons::Keyboard, "Name", point.name.empty() ? tr("Enter") : point.name);
        row(1, icons::Chat, "Description", point.description.empty() ? "--" : point.description);
        row(2, sym.image, "Icon", tr(sym.label));
        row(3, profile_art::Clock, "Expires", tr(wpPeriods[f.lifetime]));
        row(4, profile_art::Upload, "Save or send", ">");
        ui.footer("Cancel", "Up / Dn", "< / >", f.row < 2 ? "Edit" : "Select");
    } else if (isCard) {
        row(0, icons::Map, "Show on map", tr(sym.label));
        row(1, profile_art::Pin, "Go To", tr("Direct"));
        row(2, profile_art::Upload, "Forward", ">");
        row(3, icons::Remove, "Delete locally");
        row(4, icons::Info, "Details", ">");
        ui.footer("Back", "Up", "Down", "Select");
    } else if (f.page == WpPage::Destination) {
        unsigned i = 0;
        if (!point.id)
            row(i++, icons::Folder, "Save locally", tr("No radio"));
        row(i++, icons::Channel, "Send to channel", tr("Group"));
        row(i, icons::Lock, "Send to node", "PKI");
        ui.footer("Back", "Up", "Down", "Select");
    } else if (f.page == WpPage::Target) {
        const auto *node = dm ? find(f.target) : nullptr;
        const bool available = f.target != NO_ID && (dm ? node != nullptr : mesh.channelName(f.target) != nullptr);
        ui.row(101, 38, true, dm ? icons::Node : icons::Channel, available ? name(f.target) : tr("No recipients"),
               !available ? ""
               : dm       ? format("!%08x", f.target)
                          : format("CH %u", f.target),
               node ? std::string(node->user.long_name) : "");
        ui.text(10, 150, 300, tr(dm ? "Private message / PKI" : "Everyone on this channel"), 14, INK, Align::Center);
        ui.footer("Back", "Previous", "Next", "Review");
    } else {
        ui.frame.mode = slint::Work;
        const auto who = erase   ? tr("Only on this M9")
                         : local ? tr("No radio transmission")
                                 : f.destination + (dm ? format("   !%08x", f.target) : format("   CH %u", f.target));
        ui.text(8, 101, 304, who, 20, INK, Align::Center);
        const char *hint = erase   ? "Other nodes keep their copies"
                           : local ? "Save to waypoint list"
                           : dm    ? "Share exact coordinates via PKI"
                                   : "Share exact coordinates with group";
        ui.text(8, 133, 304, tr(hint), 14, INK, Align::Center, 40);
        ui.text(8, 180, 304, tr("Hold Enter to confirm"), 14, INK, Align::Center);
        ui.footer("Cancel", "", "", erase ? "Delete" : local ? "Save" : "Send");
    }
}
void paintWaypointPanel()
{
    const auto &f = *waypointForm;
    if (f.page == WpPage::Info || f.page == WpPage::Text)
        return;
    profile_art::Picture{}.paint(*display.data(), profile_art::Scene::Position, 0, false, false);
}
