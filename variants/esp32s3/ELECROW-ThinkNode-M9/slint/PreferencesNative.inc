bool writable() const
{
    return nodeDB && !redacted() && !screenLocked() && !status().locked && !pairing() && !config.security.is_managed &&
           !rebootAtMsec && !shutdownAtMsec;
}
bool soundOn() const
{
#if !MESHTASTIC_EXCLUDE_EXTERNALNOTIFICATION && !MESHTASTIC_EXCLUDE_RTTTL
    return audibleTone(rtttlConfig.ringtone) && externalNotificationModule && externalNotificationModule->canBuzz() &&
           !externalNotificationModule->getMute() && moduleConfig.external_notification.enabled &&
           moduleConfig.external_notification.alert_message_buzzer;
#else
    return false;
#endif
}
bool toggleSound()
{
#if !MESHTASTIC_EXCLUDE_EXTERNALNOTIFICATION && !MESHTASTIC_EXCLUDE_RTTTL
    if (!writable() || !externalNotificationModule || !externalNotificationModule->canBuzz() ||
        externalNotificationModule->getMute())
        return false;
    const bool on = !soundOn();
    const unsigned pin = config.device.buzzer_gpio ? config.device.buzzer_gpio : PIN_BUZZER;
    constexpr const char *bellFile = "/prefs/m9-bell";
    bool bell = moduleConfig.external_notification.alert_bell_buzzer;
    if (on) {
        concurrency::LockGuard guard(spiLock);
        auto file = FSCom.open(bellFile, FILE_O_READ);
        if (file) {
            const int saved = file.read();
            if (saved == 0 || saved == 1)
                bell = saved;
        }
    } else {
        SafeFile file(bellFile, true);
        if (file.write(uint8_t(bell)) != 1 || !file.close())
            return false;
    }
    const auto oldTone = rtttlConfig;
    if (on && !rtttlConfig.ringtone[0])
        nodeDB->loadProto("/prefs/ringtone.proto", meshtastic_RTTTLConfig_size, sizeof(rtttlConfig), &meshtastic_RTTTLConfig_msg,
                          &rtttlConfig);
    const bool replace = on && !audibleTone(rtttlConfig.ringtone);
    const auto stored = rtttlConfig;
    auto writeTone = [](const auto &tone) {
        return nodeDB->saveProto("/prefs/ringtone.proto", meshtastic_RTTTLConfig_size, &meshtastic_RTTTLConfig_msg, &tone);
    };
    if (replace) {
        strlcpy(rtttlConfig.ringtone, tones[0], sizeof(rtttlConfig.ringtone));
        if (!writeTone(rtttlConfig)) {
            rtttlConfig = oldTone;
            return false;
        }
    }
    if (!configureSound(
            uiconfig, moduleConfig, pin, on, [&] { return saveSettings(); },
            [&] {
                return nodeDB->saveProto(moduleConfigFileName, meshtastic_LocalModuleConfig_size,
                                         &meshtastic_LocalModuleConfig_msg, &moduleConfig);
            }, bell)) {
        if (replace)
            writeTone(stored);
        rtttlConfig = oldTone;
        return false;
    }
    if (on) {
        {
            concurrency::LockGuard guard(spiLock);
            if (FSCom.exists(bellFile))
                FSCom.remove(bellFile);
        }
        config.device.buzzer_gpio = pin;
        externalNotificationModule->enableM9Buzzer();
    } else {
        externalNotificationModule->stopNow();
    }
    return true;
#else
    return false;
#endif
}
IPv4 networkAddress() const override
{
    const auto &v = config.network.ipv4_config;
    return {config.network.address_mode == meshtastic_Config_NetworkConfig_AddressMode_STATIC,
            {v.ip, v.subnet, v.gateway, v.dns}};
}
bool storeAddress(const IPv4 &address) override
{
    if (!writable() || !address.valid())
        return false;
    auto &net = config.network;
    const auto previous = net.ipv4_config;
    const auto oldMode = net.address_mode;
    const bool present = net.has_ipv4_config, hadNetwork = config.has_network;
    config.has_network = true;
    net.address_mode =
        address.manual ? meshtastic_Config_NetworkConfig_AddressMode_STATIC : meshtastic_Config_NetworkConfig_AddressMode_DHCP;
    net.has_ipv4_config = address.manual;
    if (address.manual) {
        auto &v = net.ipv4_config;
        v.ip = address.values[0];
        v.subnet = address.values[1];
        v.gateway = address.values[2];
        v.dns = address.values[3];
    }
    if (nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, &config))
        return true;
    net.ipv4_config = previous;
    net.address_mode = oldMode;
    net.has_ipv4_config = present;
    config.has_network = hadNetwork;
    return false;
}
Connection connection() const override
{
    Connection link;
    link.enabled = config.network.wifi_enabled;
    link.wifi = WiFi.status() == WL_CONNECTED && uint32_t(WiFi.localIP()) != 0;
    if (link.wifi) {
        link.ssid = WiFi.SSID().c_str();
        link.channel = WiFi.channel();
        link.rssi = WiFi.RSSI();
        link.ip.manual = networkAddress().manual;
        link.ip.values = {uint32_t(WiFi.localIP()), uint32_t(WiFi.subnetMask()), uint32_t(WiFi.gatewayIP()),
                          uint32_t(WiFi.dnsIP(0))};
    }
#if !MESHTASTIC_EXCLUDE_MQTT
    link.mqttEnabled = moduleConfig.mqtt.enabled;
    link.mqtt = link.mqttEnabled && mqtt && mqtt->isConnectedDirectly();
#endif
    link.bleEnabled = config.bluetooth.enabled;
    link.ble =
        bluetoothStatus && bluetoothStatus->getConnectionState() == meshtastic::BluetoothStatus::ConnectionState::CONNECTED;
    return link;
}
bool imperial() const override
{
    return config.display.units == meshtastic_Config_DisplayConfig_DisplayUnits_IMPERIAL;
}
Criteria criteria() const override
{
    Criteria c;
    if (uiconfig.has_node_filter) {
        const auto &f = uiconfig.node_filter;
        c.flags = (f.offline_switch ? Criteria::online : 0) | (f.position_switch ? Criteria::located : 0) |
                  (f.public_key_switch ? Criteria::verified : 0) | (f.hops_away == 7 ? Criteria::direct : 0);
        c.known = f.unknown_switch;
        c.name = f.node_name;
        c.channel = f.channel > 0 && f.channel <= 8 ? f.channel : 0;
        if (f.hops_away > 0 && f.hops_away <= 14)
            c.hops = f.hops_away - 7;
    }
    if (uiconfig.has_node_highlight) {
        const auto &h = uiconfig.node_highlight;
        c.highlight = h.chat_switch | (h.position_switch << 1) | (h.telemetry_switch << 2) | (h.iaq_switch << 3);
        c.mark = h.node_name;
    }
    return c;
}
bool saveCriteria(const Criteria &c) override
{
    if (!writable() || c.name.size() >= sizeof(uiconfig.node_filter.node_name) ||
        c.mark.size() >= sizeof(uiconfig.node_highlight.node_name) || c.channel > 8 || c.hops < -6 || c.hops > 7)
        return false;
    const auto old = uiconfig;
    auto &f = uiconfig.node_filter;
    auto &h = uiconfig.node_highlight;
    uiconfig.has_node_filter = uiconfig.has_node_highlight = true;
    f.offline_switch = c.flags & Criteria::online;
    f.position_switch = c.flags & Criteria::located;
    f.public_key_switch = c.flags & Criteria::verified;
    f.unknown_switch = c.known;
    f.hops_away = c.flags & Criteria::direct ? 7 : c.hops ? c.hops + 7 : 0;
    f.channel = c.channel;
    strlcpy(f.node_name, c.name.c_str(), sizeof(f.node_name));
    h.chat_switch = c.highlight & Criteria::Chat;
    h.position_switch = c.highlight & Criteria::Location;
    h.telemetry_switch = c.highlight & Criteria::Telemetry;
    h.iaq_switch = c.highlight & Criteria::Air;
    strlcpy(h.node_name, c.mark.c_str(), sizeof(h.node_name));
    if (saveSettings())
        return true;
    uiconfig = old;
    return false;
}
Place homePosition() const override
{
    const auto &p = uiconfig.map_data.home;
    return uiconfig.has_map_data && uiconfig.map_data.has_home ? Place{p.latitude, p.longitude, p.zoom} : Place{};
}
bool saveHome(Place place) override
{
    if (!writable() || !place.valid())
        return false;
    const auto old = uiconfig;
    uiconfig.has_map_data = uiconfig.map_data.has_home = true;
    auto &p = uiconfig.map_data.home;
    p.latitude = place.lat;
    p.longitude = place.lon;
    p.zoom = place.zoom;
    if (saveSettings())
        return true;
    uiconfig = old;
    return false;
}
bool fixed() const override
{
    return config.position.fixed_position;
}
Place fixedPosition() const override
{
    return {localPosition.latitude_i, localPosition.longitude_i, 13, localPosition.altitude, localPosition.has_altitude};
}
bool setFixed(Place place) override
{
    if (!writable() || (place.zoom && (!place.valid() || (!place.lat && !place.lon))) ||
        !nodeDB->getMeshNode(nodeDB->getNodeNum()))
        return false;
    const bool previous = fixed();
    const auto old = localPosition;
    meshtastic_Position next{};
    if (place.zoom) {
        next.has_latitude_i = next.has_longitude_i = true;
        next.latitude_i = place.lat;
        next.longitude_i = place.lon;
        if (place.hasAltitude || old.has_altitude) {
            next.has_altitude = true;
            next.altitude = place.hasAltitude ? place.altitude : old.altitude;
        }
        next.location_source = meshtastic_Position_LocSource_LOC_MANUAL;
        next.time = getValidTime(RTCQualityFromNet);
        next.timestamp = 0;
    }
    config.position.fixed_position = place.zoom != 0;
    const auto id = nodeDB->getNodeNum();
    nodeDB->updatePosition(id, next, RX_SRC_LOCAL);
    nodeDB->setLocalPosition(next);
    if (!nodeDB->saveM9Position()) {
        config.position.fixed_position = previous;
        nodeDB->updatePosition(id, old, RX_SRC_LOCAL);
        nodeDB->setLocalPosition(old);
        nodeDB->saveM9Position();
        return false;
    }
    pending.note(id);
    dirty = true;
    return true;
}
