IPv4 address;
mutable bool linked = false;
mutable unsigned level = 0;
static constexpr const char *fields[] = {"IP", "Netmask", "Gateway", "DNS"};

void networkPanel(slint::ListFrame &p) const
{
    const auto tr = [&](const char *s) { return trStatic(p.language, s); };
    const auto link = mesh.connection();
    linked = link.wifi;
    level = link.strength();
    p.title(tr("Connection status"), tr(linked ? "Connected" : link.enabled ? "Disconnected" : "Off"));
    p.box(6, 37, 308, 59, INK, 7);
    p.text(61, 41, 172, linked ? link.ssid : "Wi-Fi", 20, AMBER);
    p.right(304, 46, 74, linked ? std::to_string(link.rssi) + " dBm" : "-- dBm", 14, AMBER);
    const auto detail = linked ? "CH " + std::to_string(link.channel) + "  /  " + (link.ip.manual ? "STATIC" : "DHCP") : "--";
    p.text(62, 68, 124, detail, 12, AMBER);
    for (unsigned i = 0; i < 16; ++i)
        p.box(191 + i * 7, 72, 5, 8, AMBER, 0, linked && i * 100 < 16 * level ? 0 : 1);
    for (unsigned i = 0; i < 4; ++i) {
        const int x = 11 + 156 * (i % 2), y = 99 + 39 * (i / 2);
        p.text(x, y, 145, tr(fields[i]), 12);
        const auto ip = link.ip.values[i];
        p.text(x, y + 14, 145, linked && ip ? IPv4::print(ip) : "--", 14);
    }
    p.box(159, 101, 1, 71, INK);
    p.box(8, 135, 304, 1, INK);
    auto service = [&](int x, const char *label, bool enabled, bool up) {
        p.box(x, 181, 150, 30, INK, 5, up ? 0 : 1);
        const auto ink = up ? AMBER : INK;
        p.box(x + 8, 192, 7, 7, ink, 3, up ? 0 : 1);
        p.text(x + 20, 188, 51, label, 14, ink);
        p.right(x + 143, 188, 78, tr(!enabled ? "Off" : up ? "Online" : "Idle"), 12, ink);
    };
    service(6, "MQTT", link.mqttEnabled, link.mqtt);
    service(164, "BLE", link.bleEnabled, link.ble);
    p.footer("Back", "", "IPv4", "Close");
}
void paintWifi(Raster &r) const
{
    // Draw the three radio arcs directly into the 1-bit plane, with no textures.
    for (int y = 0; y <= 21; ++y)
        for (int x = -21; x <= 21; ++x) {
            int d = x * x + y * y;
            const bool dot = d <= 9;
            const bool wedge = std::abs(x) * 3 <= y * 4;
            const bool arc =
                (d >= 49 && d <= 81 && level > 0) || (d >= 144 && d <= 196 && level > 32) || (d >= 289 && d <= 400 && level > 64);
            const bool cross = !linked && y >= 2 && y <= 20 && std::abs(std::abs(x) - std::abs(y - 11)) <= 1;
            r.put(34 + x, 76 - y, cross || (linked && (dot || (wedge && arc))));
        }
}
void addressKey(Key k)
{
    const auto c = k.code;
    if (c == Escape || (c == Left && mode != Mode::AddressEdit)) {
        if (mode == Mode::Address)
            mode = Mode::List;
        else
            mode = Mode::Address;
        clear();
        return;
    }
    if (mode == Mode::AddressConfirm) {
        if (c == Enter && k.held) {
            if (mesh.storeAddress(address)) {
                mode = Mode::List;
                feedback = "Saved / restart to apply";
            } else {
                mode = Mode::Address;
                feedback = "Not saved / check value";
            }
        }
        return;
    }
    if (mode == Mode::AddressEdit) {
        if (c == Enter) {
            if (!IPv4::parse(input.text, address.values[option - 1])) {
                feedback = "Invalid address";
                return;
            }
            clear();
            mode = Mode::Address;
        } else if (c == Backspace) {
            if (k.held)
                input.set("");
            else
                input.erase();
        } else if (c == Left)
            input.left();
        else if (c == Right)
            input.right();
        else if ((c == '.' || (c >= '0' && c <= '9')) && input.text.size() < 15)
            input.insert(std::string(1, char(c)));
        return;
    }
    if (c == Down || c == Up) {
        if (!address.manual)
            option = option ? 0 : 5;
        else
            option = (option + (c == Down ? 1 : 5)) % 6;
    }
    if (c != Enter && c != Right)
        return;
    if (!option)
        address.manual = !address.manual;
    else if (option == 5) {
        if (!address.valid())
            feedback = "Invalid address";
        else
            mode = Mode::AddressConfirm;
    } else if (address.manual) {
        mode = Mode::AddressEdit;
        input.set(IPv4::print(address.values[option - 1]));
    }
}
void addressPanel(slint::ListFrame &p) const
{
    const auto tr = [&](const char *s) { return trStatic(p.language, s); };
    p.title("Wi-Fi / IPv4", feedback ? tr(feedback) : address.manual ? "STATIC" : "DHCP");
    if (mode == Mode::AddressEdit) {
        p.frame.mode = slint::Work;
        auto value = input.text;
        value.insert(input.cursor, "|");
        p.text(12, 61, 296, tr(fields[option - 1]), 14);
        p.box(8, 93, 304, 48, INK, 6);
        p.text(17, 105, 286, value, 20, AMBER);
        p.text(12, 158, 296, tr("Hold Delete to clear"), 14);
        p.footer("Cancel", "Left", "Right", "Apply");
    } else if (mode == Mode::AddressConfirm) {
        p.frame.mode = slint::Work;
        p.text(14, 62, 292, tr("Apply IP settings?"), 20, INK, Align::Center, 48);
        p.text(14, 116, 292, tr("Saved / restart to apply"), 14, INK, Align::Center);
        p.text(14, 164, 292, tr("Hold Enter to confirm"), 14, INK, Align::Center);
        p.footer("Cancel", "", "", "Hold OK");
    } else {
        p.frame.mode = slint::List;
        p.row(37, 30, option == 0, icons::Wifi, "DHCP", tr(address.manual ? "Off" : "On"));
        for (unsigned i = 0; i < 4; ++i)
            p.row(67 + i * 30, 30, option == i + 1, {}, tr(fields[i]), address.manual ? IPv4::print(address.values[i]) : "--");
        p.row(187, 30, option == 5, icons::Check, tr("Apply"));
        p.footer("Cancel", "Up", "Down", "Select");
    }
}
