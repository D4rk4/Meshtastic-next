NodeSensors sensors(uint32_t id) const override
{
    NodeSensors result;
    meshtastic_PositionLite pos{};
    meshtastic_DeviceMetrics device{};
    meshtastic_EnvironmentMetrics env{};
    result.position = nodeDB->copyNodePosition(id, pos) && pos.altitude != 0;
    result.altitude = pos.altitude;
    if (id == nodeDB->getNodeNum() && localPosition.has_altitude) {
        result.position = true;
        result.altitude = localPosition.altitude;
    }
    result.power = nodeDB->copyNodeTelemetry(id, device) && device.has_voltage;
    result.volts = device.voltage;
    if (nodeDB->copyNodeEnvironment(id, env)) {
        result.temperature = env.has_temperature;
        result.celsius = env.temperature;
        result.humidity = env.has_relative_humidity;
        result.percent = env.relative_humidity;
        result.air = env.has_iaq;
        result.iaq = env.iaq;
        result.current = env.has_current;
        result.milliamps = env.current;
        result.environmentPower = env.has_voltage;
        result.sensorVolts = env.voltage;
        result.pressure = env.has_barometric_pressure;
        result.hpa = env.barometric_pressure;
    }
    return result;
}

unsigned ignoredCount() const override
{
    unsigned count = 0;
    uint32_t index = 0;
    while (const auto *node = nodeDB->readNextMeshNode(index))
        count += nodeInfoLiteIsIgnored(node);
    return count;
}
NodeRecord ignoredAt(unsigned wanted) const override
{
    uint32_t index = 0;
    while (const auto *node = nodeDB->readNextMeshNode(index)) {
        if (nodeInfoLiteIsIgnored(node) && wanted-- == 0) {
            NodeRecord result;
            result.id = node->num;
            strlcpy(result.user.short_name, node->short_name, sizeof(result.user.short_name));
            strlcpy(result.user.long_name, node->long_name, sizeof(result.user.long_name));
            return result;
        }
    }
    return {};
}
bool cardOperation(DeviceOp op)
{
    map.release();
    concurrency::LockGuard guard(spiLock);
    if (op == DeviceOp::Eject) {
        SD.end();
        return true;
    }
    SD.end();
    if (SD.begin(SDCARD_CS, SPI_HSPI, SD_SPI_FREQUENCY, "/sd", 5, false))
        return op == DeviceOp::Mount;
    return op == DeviceOp::Repair && SD.begin(SDCARD_CS, SPI_HSPI, SD_SPI_FREQUENCY, "/sd", 5, true);
}

// Caller holds the SD lock. Stage and read back before replacing the previous snapshot.
template <class FileType> bool writeCardFile(const char *path, const FileType &file, bool replace)
{
    const auto temp = std::string(path) + ".tmp";
    if (SD.exists(temp.c_str()))
        return false;
    auto out = SD.open(temp.c_str(), FILE_WRITE);
    if (!out)
        return false;
    const bool written = out.write(file.bytes, file.length) == file.length;
    out.flush();
    out.close();
    FileType check;
    auto in = SD.open(temp.c_str(), FILE_READ);
    const bool verified = written && in && in.size() == file.length && in.read(check.bytes, file.length) == file.length &&
                          !memcmp(file.bytes, check.bytes, file.length);
    in.close();
    const auto previous = std::string(path) + ".prev";
    if (verified && !SD.exists(previous.c_str()) && (!replace || SD.rename(path, previous.c_str()))) {
        if (SD.rename(temp.c_str(), path))
            return !replace || SD.remove(previous.c_str());
        if (replace)
            SD.rename(previous.c_str(), path);
    }
    SD.remove(temp.c_str());
    return false;
}

bool uiProfile(bool load)
{
    static constexpr char path[] = "/m9-ui.bin";
    UiProfile snapshot;
    {
        concurrency::LockGuard guard(spiLock);
        if (SD.cardType() == CARD_NONE)
            return false;
        if (!load)
            return snapshot.encode(uiconfig, inverted()) && writeCardFile(path, snapshot, SD.exists(path));
        auto in = SD.open(path, FILE_READ);
        if (!in || in.size() != snapshot.length || in.read(snapshot.bytes, snapshot.length) != snapshot.length ||
            !snapshot.valid())
            return false;
    }
    const auto previous = uiconfig;
    snapshot.apply(uiconfig);
    uiconfig.theme = snapshot.light() ? meshtastic_Theme_LIGHT : meshtastic_Theme_DARK;
    if (!saveSettings()) {
        uiconfig = previous;
        return false;
    }
    if (!uiconfig.banner_enabled)
        banner.clear();
    return true;
}

bool identityFile(bool restore, bool replace = false)
{
#if !(MESHTASTIC_EXCLUDE_PKI_KEYGEN || MESHTASTIC_EXCLUDE_PKI)
    if (!myNodeInfo.device_id.size || config.lora.region == meshtastic_Config_LoRaConfig_RegionCode_UNSET)
        return false;
    char path[44] = "/keys/";
    for (unsigned i = 0; i < 16; ++i)
        snprintf(path + 6 + 2 * i, 3, "%02x", myNodeInfo.device_id.bytes[i]);
    strcat(path, ".yml");
    IdentityFile file;
    if (!restore) {
        if (config.security.private_key.size != 32 || config.security.public_key.size != 32 ||
            !file.make(config.security.private_key.bytes, config.security.public_key.bytes, [](uint8_t *out, const uint8_t *in) {
                size_t len = 0;
                return !mbedtls_base64_encode(out, 45, &len, in, 32) && len == 44;
            }))
            return false;
        concurrency::LockGuard guard(spiLock);
        if (SD.cardType() == CARD_NONE || (!SD.exists("/keys") && !SD.mkdir("/keys")) || (SD.exists(path) != replace))
            return false;
        return writeCardFile(path, file, replace);
    }
    {
        concurrency::LockGuard guard(spiLock);
        auto in = SD.open(path, FILE_READ);
        if (!in || in.size() != file.length || in.read(file.bytes, file.length) != file.length)
            return false;
    }
    if (!file.parse(file.length,
                    [](uint8_t *out, const uint8_t *in) {
                        size_t len = 0;
                        return !mbedtls_base64_decode(out, 32, &len, in, 44) && len == 32;
                    }) ||
        (file.secret[0] & 7) || (file.secret[31] & 0xc0) != 0x40)
        return false;
    meshtastic_Config_SecurityConfig_public_key_t derived{};
    derived.size = 32;
    if (!Curve25519::eval(derived.bytes, file.secret, nullptr) || memcmp(derived.bytes, file.pub, 32) ||
        nodeDB->checkLowEntropyPublicKey(derived) || NodeDB::keyYieldsReservedNodeNum(derived))
        return false;
    // The normal boot path rebuilds owner, node number and caches from this single persisted config.
    auto staged = std::unique_ptr<meshtastic_LocalConfig>(new (std::nothrow) meshtastic_LocalConfig(config));
    if (!staged)
        return false;
    staged->has_security = true;
    staged->security.public_key = derived;
    staged->security.private_key.size = 32;
    memcpy(staged->security.private_key.bytes, file.secret, 32);
    const bool ok = nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, staged.get());
    meshtastic_security::secure_zero(staged.get(), sizeof(*staged));
    return ok;
#else
    return false;
#endif
}

static constexpr const char *tones[] = {"Bell:d=8,o=6,b=150:g,4c7", "Pulse:d=16,o=6,b=120:e,p,e", "Chirp:d=16,o=6,b=150:c,e,g"};
bool inverted() const override
{
    return uiconfig.theme == meshtastic_Theme_LIGHT;
}
Language uiLanguage() const override
{
    return languageFromWire(uiconfig.language);
}

std::string describe(DeviceOp op) const override
{
    switch (op) {
    case DeviceOp::Backlight:
        return uiconfig.keyboard_backlight == 1 ? "On" : uiconfig.keyboard_backlight == 2 ? "Auto" : "Off";
    case DeviceOp::Theme:
        return uiconfig.theme == meshtastic_Theme_LIGHT ? "Inverted" : "Classic";
    case DeviceOp::Units:
        return imperial() ? "Imperial" : "Metric";
    case DeviceOp::BannerAlert:
        return uiconfig.banner_enabled ? "On" : "Off";
    case DeviceOp::TimeoutSeconds:
        return std::to_string(uiconfig.screen_timeout);
    case DeviceOp::Language:
        return localeInfo(uiLanguage()).name;
#if !MESHTASTIC_EXCLUDE_RTTTL
    case DeviceOp::Ringtone:
        for (const auto *tone : tones)
            if (strcmp(rtttlConfig.ringtone, tone) == 0)
                return std::string(tone, strchr(tone, ':') - tone);
        return "Custom";
#endif
    default:
        return {};
    }
}

void forgetChatNotices(uint32_t id)
{
    if (id >= 8)
        unread.forgetSender(id);
    else
        unread.clear(id);
    if (banner.chat == id || banner.sender == id)
        banner.clear();
}
bool perform(DeviceOp op, uint32_t id = 0) override
{
    if (!nodeDB || screenLocked() || status().locked || redacted() || config.security.is_managed || pairing() || rebootAtMsec ||
        shutdownAtMsec)
        return false;
    switch (op) {
    case DeviceOp::SaveUiProfile:
    case DeviceOp::LoadUiProfile:
        return uiProfile(op == DeviceOp::LoadUiProfile);
    case DeviceOp::Units: {
        const auto before = config.display.units;
        config.display.units = imperial() ? meshtastic_Config_DisplayConfig_DisplayUnits_METRIC
                                          : meshtastic_Config_DisplayConfig_DisplayUnits_IMPERIAL;
        if (nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, &config))
            return true;
        config.display.units = before;
        return false;
    }
    case DeviceOp::BannerAlert:
    case DeviceOp::TimeoutSeconds:
    case DeviceOp::Language:
    case DeviceOp::Backlight:
    case DeviceOp::Theme: {
        const auto previous = uiconfig;
        if (op == DeviceOp::BannerAlert)
            uiconfig.banner_enabled = !uiconfig.banner_enabled;
        else if (op == DeviceOp::TimeoutSeconds) {
            if (id > 900)
                return false;
            uiconfig.screen_timeout = id;
        } else if (op == DeviceOp::Language) {
            if (id >= languages.size())
                return false;
            uiconfig.language = static_cast<meshtastic_Language>(languages[id].wire);
        } else if (op == DeviceOp::Backlight)
            uiconfig.keyboard_backlight =
                static_cast<decltype(uiconfig.keyboard_backlight)>((uiconfig.keyboard_backlight + 1) % 3);
        else
            uiconfig.theme = uiconfig.theme == meshtastic_Theme_LIGHT ? meshtastic_Theme_DARK : meshtastic_Theme_LIGHT;
        if (saveSettings()) {
            if (!uiconfig.banner_enabled)
                banner.clear();
            return true;
        }
        uiconfig = previous;
        return false;
    }
#if !MESHTASTIC_EXCLUDE_RTTTL
    case DeviceOp::Ringtone: {
        unsigned next = 0;
        for (unsigned i = 0; i < std::size(tones); ++i)
            if (!strcmp(rtttlConfig.ringtone, tones[i]))
                next = (i + 1) % std::size(tones);
        meshtastic_RTTTLConfig tone{};
        strlcpy(tone.ringtone, tones[next], sizeof(tone.ringtone));
        if (!nodeDB->saveProto("/prefs/ringtone.proto", meshtastic_RTTTLConfig_size, &meshtastic_RTTTLConfig_msg, &tone))
            return false;
        rtttlConfig = tone;
        return true;
    }
#endif
    case DeviceOp::Mount:
    case DeviceOp::Eject:
    case DeviceOp::Repair:
        return cardOperation(op);
    case DeviceOp::Backup:
        return identityFile(false);
    case DeviceOp::RefreshBackup:
        return identityFile(false, true);
    case DeviceOp::Restore:
        if (!identityFile(true))
            return false;
        break;
    case DeviceOp::Import:
        return importHistory();
    case DeviceOp::Favorite: {
        auto it = peers.find(id);
        if (it == peers.end() || id == nodeDB->getNodeNum() || !nodeDB->getMeshNode(id))
            return false;
        const bool wanted = !nodeDB->isFavorite(id);
        if (!nodeDB->set_favorite(wanted, id) || nodeDB->isFavorite(id) != wanted)
            return false;
        it->second.favorite = wanted;
        ++nodeVersion;
        return true;
    }
    case DeviceOp::Ignore:
    case DeviceOp::Unignore: {
        auto *node = nodeDB->getMeshNode(id);
        if (!node || id == nodeDB->getNodeNum())
            return false;
        const bool before = nodeInfoLiteIsIgnored(node);
        const bool wanted = op == DeviceOp::Ignore;
        if (before == wanted)
            return true;
        if (!nodeDB->setProtectedFlag(node, NODEINFO_BITFIELD_IS_IGNORED_MASK, wanted))
            return false;
        if (!nodeDB->saveM9Nodes()) {
            nodeInfoLiteSetBit(node, NODEINFO_BITFIELD_IS_IGNORED_MASK, before);
            return false;
        }
        if (wanted) {
            nodeDB->eraseNodeSatellites(id);
            messageStore.deleteAllMessagesFromNode(id);
            forgetChatNotices(id);
            syncChats(true);
        }
        pending.note(id);
        syncNodes(true);
        return !wanted || nodeDB->saveM9Nodes();
    }
    case DeviceOp::RemoveNode:
        if (id == nodeDB->getNodeNum() || !nodeDB->getMeshNode(id))
            return false;
        nodeDB->removeNodeByNum(id);
        messageStore.deleteAllMessagesFromNode(id);
        forgetChatNotices(id);
        syncChats(true);
        syncNodes(true);
        return nodeDB->getMeshNode(id) == nullptr && nodeDB->saveM9Nodes();
    case DeviceOp::DeleteChat:
        if (!messageStore.deleteM9Chat(id))
            return false;
        unread.clear(id);
        if (banner.chat == id)
            banner.clear();
        syncChats(true);
        return true;
    case DeviceOp::ClearChats:
        if (!messageStore.clearM9Chats())
            return false;
        banner.clear();
        unread.clearAll();
        syncChats(true);
        return true;
    case DeviceOp::ClearNodes:
        nodeDB->resetNodes(false);
        syncNodes(true);
        return true;
    case DeviceOp::DisableBle:
    case DeviceOp::Program: {
        auto next = std::unique_ptr<meshtastic_LocalConfig>(new (std::nothrow) meshtastic_LocalConfig(config));
        if (!next)
            return false;
        next->has_bluetooth = true;
        next->bluetooth.enabled = op == DeviceOp::Program;
        if (next->bluetooth.enabled) {
            next->has_network = true;
            next->network.wifi_enabled = false;
            next->bluetooth.mode = meshtastic_Config_BluetoothConfig_PairingMode_RANDOM_PIN;
        }
        const bool ok = nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, next.get());
        meshtastic_security::secure_zero(next.get(), sizeof(*next));
        if (!ok)
            return false;
        break;
    }
    case DeviceOp::ResetConfig:
        if (!nodeDB->factoryReset(false))
            return false;
        break;
    case DeviceOp::Shutdown:
    case DeviceOp::Reboot:
        break;
    default:
        return false;
    }
    active.stop();
    if (op != DeviceOp::ResetConfig)
        messageStore.saveToFlash();
    (op == DeviceOp::Shutdown ? shutdownAtMsec : rebootAtMsec) = Time::timerEndsAtMillis(250);
    return true;
}
