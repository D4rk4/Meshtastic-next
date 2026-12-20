static std::string interval(uint32_t seconds)
{
    if (!seconds)
        return "AUTO";
    if (seconds % 3600 == 0)
        return std::to_string(seconds / 3600) + " h";
    if (seconds % 60 == 0)
        return std::to_string(seconds / 60) + " min";
    return std::to_string(seconds) + " s";
}
void hero(slint::ListFrame &p) const
{
    std::string top, bottom;
    scene = Scene::Broker;
    forward = reverse = moving = false;
    if (page == Page::Route || page == Page::Slots) {
        const auto id = page == Page::Slots ? numbers[index] : slot;
        const auto c = page == Page::Slots ? routes[id] : route;
        scene = Scene::Route;
        forward = c.uplink;
        reverse = c.downlink;
        top = "CH " + std::to_string(id) + "   " + (mesh.channelName(id) ? mesh.channelName(id) : "--");
        bottom = "UP " + std::string(toggle(forward)) + "   DN " + toggle(reverse);
    } else if (isRadio()) {
        scene = Scene::Radio;
        const auto s = mesh.status();
        forward = s.tx;
        top = radio.usePreset ? (s.preset ? s.preset : "LoRa")
                              : value(F::Spread) + "  " + value(F::Bandwidth) + "  " + value(F::Coding);
        bottom =
            std::string(s.region ? s.region : "--") + "   TX " + (s.tx ? value(F::Power) : tr("Off")) + "   H" + value(F::Hops);
    } else if (isPosition()) {
        scene = Scene::Position;
        const bool fixed = position.fixed;
        forward = position.smartEnabled && !fixed && position.gpsMode == 1;
        top = fixed                   ? tr("Fixed position")
              : position.gpsMode != 1 ? "GPS  /  " + std::string(tr("Off"))
                                      : std::string("GPS  /  ") + tr(mesh.status().localFix ? "Active" : "No GPS fix");
        bottom = std::to_string(position.smartDistance ? position.smartDistance : 100) + " m   /   " +
                 interval(position.smartInterval);
        if (!position.smartEnabled)
            bottom = std::string(tr("Smart beacon")) + "   " + tr("Off");
    } else if (isWifi()) {
        top = wifi.ssid.empty() ? "Wi-Fi" : wifi.ssid;
        bottom = wifi.method == WifiProfile::Method::Peap ? "PEAP / MSCHAPv2" : value(F::WifiMethod);
    } else if (page == Page::MapReport) {
        scene = Scene::Position;
        forward = mqtt.report && mqtt.location;
        top = std::string("MQTT   /   ") + toggle(forward);
        bottom =
            std::to_string(mqtt.precision ? mqtt.precision : 14) + " bit   /   " + interval(mqtt.interval ? mqtt.interval : 3600);
    } else {
        forward = mqtt.enabled && (up || (mqtt.report && mqtt.location));
        reverse = mqtt.enabled && down;
        const auto host = mqtt.host.empty() ? std::string(mqtt_profile::defaultHost) : mqtt.host;
        top = host + ":" + std::to_string(mqtt_profile::effectivePort(mqtt));
        if (page == Page::Server)
            bottom = std::string(mqtt.tls ? "TLS" : "TCP") + "   /   " + value(F::Root);
        else if (!up && !down && !(mqtt.report && mqtt.location))
            bottom = tr("No active routes");
        else {
            const auto link = mesh.connection();
            const char *state = !mqtt.enabled ? "Off" : dirty ? "Pending" : mqtt.proxy ? "Proxy" : link.mqtt ? "Online" : "Idle";
            bottom = std::string(tr(state)) + "   /   " + std::to_string(up) + " UP   " + std::to_string(down) + " DN";
        }
    }
    moving = forward || reverse;
    p.box(6, 37, 308, 56, INK, 7);
    p.box(120, 45, 1, 40, AMBER);
    p.text(129, 40, 179, top, top.size() < 19 ? 20 : 14, AMBER);
    p.text(129, 68, 179, bottom, 14, AMBER);
}
std::string hint(F f) const
{
    switch (f) {
    case F::WifiPassword:
        if (wifi_profile::needsPassword(wifi, initialWifi))
            return tr("Enter a new password");
        [[fallthrough]];
    case F::Password:
        return tr("Keep saved password");
    case F::WifiIdentity:
        return tr("Blank uses username");
    case F::Host:
        return std::string(mqtt_profile::defaultHost);
    case F::Port:
        return "0 = Auto   /   1 - 65535";
    case F::Root:
        return "msh / EU_868";
    case F::MapBits:
        return "0 = 14   /   12 - 15 bit";
    case F::ChannelBits:
        return "0 = " + std::string(tr("Off")) + "   /   1 - " + std::to_string(limit) + " bit";
    case F::MapInterval:
        return "0 = 3600   /   3600 - 2147483 s";
    case F::Hops:
        return "0 - 7";
    case F::Power:
        return "0 = Auto   /   " + std::to_string(radio.minPower) + " ... " + std::to_string(radio.maxPower) + " dBm";
    case F::Minimum:
    case F::Broadcast: {
        auto minimum = f == F::Minimum ? position.minSmartInterval : position.minBroadcastInterval;
        return minimum ? "0 = Auto   /   min " + std::to_string(minimum) + " s" : tr("0 = automatic");
    }
    case F::Distance:
        return "0 = 100 m";
    default:
        return tr("Hold Delete to clear");
    }
}
void drawEdit(slint::ListFrame &p) const
{
    const auto row = items()[index];
    const auto f = row.field;
    const bool mask = f == F::Password || f == F::WifiPassword;
    const auto limitBytes = maxBytes(f);
    const auto size = unsigned(input.text.size());
    p.title(tr(row.label), mask ? tr("Private") : std::to_string(size) + " / " + std::to_string(limitBytes));
    p.box(6, 48, 308, 76, INK, 6);
    std::string display = mask ? std::string(size, '*') : input.text;
    display.insert(input.cursor, "|");
    p.text(16, 60, 286, display, isText(f) ? 14 : 20, AMBER, Align::Start, 52);
    p.box(14, 132, 292, 6, INK, 2, 1);
    if (size)
        p.box(16, 134, 288 * size / limitBytes, 2, INK);
    p.text(10, 154, 300, feedback ? tr(feedback) : hint(f), 14, INK, Align::Center, 52);
    p.footer("Cancel", "Left", "Right", "Apply");
}
void drawVerify(slint::ListFrame &p) const
{
    const bool discard = mode == Mode::Discard;
    const bool more = !discard && warningIndex + 1 < warningCount;
    const auto step = std::to_string(warningIndex + 1) + " / " + std::to_string(warningCount);
    p.title(title(), !discard && warningCount > 1 ? step : tr(discard ? "Cancel" : "Confirm"));
    p.box(6, 42, 308, 118, INK, 6);
    p.text(16, 51, 288, tr(discard ? "Discard changes?" : warnings[warningIndex]), 14, AMBER, Align::Start, 104);
    p.text(10, 168, 300,
           tr(more                    ? "Next"
              : !discard && restart() ? "Apply and restart?"
                                      : "Hold Enter to confirm"),
           14, INK, Align::Center, 42);
    p.footer("Cancel", "", "", more ? "Next" : "Hold OK");
}
void drawProfile(slint::ListFrame &p) const
{
    p.frame.mode = slint::Work;
    moving = false;
    if (mode == Mode::Scan) {
        const auto result = scanResults();
        scanPending = result.state == WifiScanResult::State::Running;
        painted = ticks();
        p.title(tr("Scan networks"), tr(scanPending ? "Scanning" : result.state == WifiScanResult::State::Failed ? "Scan failed" : "Select"));
        if (result.state != WifiScanResult::State::Ready || result.networks.empty()) {
            p.text(10, 78, 300, tr(scanPending ? "Scanning" : result.state == WifiScanResult::State::Failed ? "Scan failed" : "No networks found"),
                   20, INK, Align::Center, 45);
        } else {
            const auto selected = std::min<size_t>(scanIndex, result.networks.size() - 1);
            const auto top = selected < 6 ? 0 : selected - 5;
            for (size_t i = top; i < result.networks.size() && i < top + 6; ++i) {
                const auto &ap = result.networks[i];
                const char *type = ap.method == WifiProfile::Method::Open ? "Open network"
                                   : ap.method == WifiProfile::Method::Personal ? "Personal" : "802.1X";
                p.row(37 + int(i - top) * 30, 30, i == selected, icons::Wifi, ap.ssid,
                      std::string(tr(type)) + " " + std::to_string(ap.rssi) + " dBm");
            }
        }
        p.footer("Cancel", "Up", "Down", "Select");
        return;
    }
    if (mode == Mode::Edit)
        return drawEdit(p);
    if (mode == Mode::Verify || mode == Mode::Discard)
        return drawVerify(p);
    if (mode == Mode::Saved) {
        p.title(title(), tr("Saved"));
        p.box(8, 64, 304, 87, INK, 6);
        p.text(14, 91, 292, tr(restart() ? "Restart required" : "Saved"), 20, AMBER, Align::Center, 42);
        p.footer("Back", "", "", "Close");
        return;
    }
    const unsigned n = count();
    p.title(title(), std::string(dirty ? "*  " : "") + std::to_string(index + 1) + " / " + std::to_string(n));
    if (feedback) {
        p.box(6, 37, 308, 56, INK, 7);
        p.text(15, 46, 290, tr(feedback), 14, AMBER, Align::Center, 40);
    } else
        hero(p);
    const auto first = index < 4 ? 0 : index - 3;
    for (unsigned i = first; i < n && i < first + 4; ++i) {
        const int y = 97 + 30 * (i - first);
        if (page == Page::Slots) {
            unsigned id = numbers[i];
            auto name = mesh.channelName(id);
            p.row(y, 30, index == i, icons::Channel, "CH " + std::to_string(id) + "  " + (name ? name : "--"),
                  directions(routes[id]));
        } else {
            auto row = items()[i];
            p.row(y, 30, index == i, row.icon, tr(row.label), value(row.field));
        }
    }
    p.footer("Back", "Up", "Down", page != Page::Slots && items()[index].field == F::Apply ? "Apply" : "Select");
}
