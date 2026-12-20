struct MqttModuleStage {
    std::unique_ptr<meshtastic_LocalModuleConfig> value;
    MqttModuleStage() : value(new(std::nothrow) meshtastic_LocalModuleConfig(moduleConfig)) {}
    ~MqttModuleStage()
    {
        if (value)
            meshtastic_security::secure_zero(value.get(), sizeof(*value));
    }
};

struct MqttChannelStage {
    std::unique_ptr<meshtastic_ChannelFile> value;
    MqttChannelStage() : value(new(std::nothrow) meshtastic_ChannelFile(channelFile)) {}
    ~MqttChannelStage()
    {
        if (value)
            meshtastic_security::secure_zero(value.get(), sizeof(*value));
    }
};

bool mqttCanSave() const
{
    return nodeDB && service && lit && !redacted() && !screenLocked() && !status().locked && !config.security.is_managed &&
           !pairing() && !rebootAtMsec && !shutdownAtMsec;
}

void restartAfterNetworkSave()
{
    active.stop();
    messageStore.saveToFlash();
    rebootAtMsec = Time::timerEndsAtMillis(250);
}

bool mqttChannelSlot(unsigned slot) const
{
    constexpr size_t capacity = sizeof(channelFile.channels) / sizeof(channelFile.channels[0]);
    return channelFile.channels_count <= capacity && slot < channelFile.channels_count;
}

MqttProfile brokerDefaults() const override
{
    MqttProfile p;
#if !MESHTASTIC_EXCLUDE_MQTT
    p.host = default_mqtt_address;
    p.user = default_mqtt_username;
    p.root = default_mqtt_root;
    p.encryption = default_mqtt_encryption_enabled;
    p.tls = default_mqtt_tls_enabled;
    p.hasPassword = p.useDefaultAccount = true;
#endif
    return p;
}

MqttProfile mqttProfile() const override
{
    MqttProfile result;
#if !MESHTASTIC_EXCLUDE_MQTT
    if (redacted())
        return result;
    const auto &stored = moduleConfig.mqtt;
    if (!moduleConfig.has_mqtt && !stored.address[0] && !stored.username[0] && !stored.password[0] && !stored.root[0])
        return brokerDefaults();
    const std::string address(stored.address, strnlen(stored.address, sizeof(stored.address)));
    if (!mqtt_profile::splitAddress(address, result.host, result.port))
        result.host = address;
    result.user.assign(stored.username, strnlen(stored.username, sizeof(stored.username)));
    result.root.assign(stored.root, strnlen(stored.root, sizeof(stored.root)));
    result.enabled = stored.enabled;
    result.tls = stored.tls_enabled;
    result.encryption = stored.encryption_enabled;
    result.json = stored.json_enabled;
    result.proxy = stored.proxy_to_client_enabled;
    result.report = stored.map_reporting_enabled;
    if (stored.has_map_report_settings) {
        result.location = stored.map_report_settings.should_report_location;
        result.interval = stored.map_report_settings.publish_interval_secs;
        result.precision = stored.map_report_settings.position_precision;
    }
    result.hasPassword = stored.password[0] != '\0';
    if (result.root.empty())
        result.root = default_mqtt_root;
    if (!result.proxy && mqtt_profile::sameHost(result.host, default_mqtt_address) && result.user == default_mqtt_username &&
        std::string_view(stored.password, strnlen(stored.password, sizeof(stored.password))) == default_mqtt_password)
        result.useDefaultAccount = true;
    if (address.empty() && !result.proxy) {
        result.host = default_mqtt_address;
        result.user = default_mqtt_username;
        result.useDefaultAccount = result.hasPassword = true;
    }
#endif
    return result;
}

ChannelRoute channelRoute(unsigned slot) const override
{
    ChannelRoute result;
    if (redacted() || !mqttChannelSlot(slot))
        return result;
    const auto &channel = channels.getByIndex(slot);
    if (channel.role == meshtastic_Channel_Role_DISABLED || !channel.has_settings)
        return result;
    result.revision = channels.channelRevision();
    result.uplink = channel.settings.uplink_enabled;
    result.downlink = channel.settings.downlink_enabled;
    result.precision = getPositionPrecisionForChannel(uint8_t(slot));
    return result;
}

unsigned channelPrecisionLimit(unsigned slot) const override
{
    if (redacted() || !mqttChannelSlot(slot))
        return 0;
    const auto &channel = channels.getByIndex(slot);
    const bool available = channel.role != meshtastic_Channel_Role_DISABLED && channel.has_settings;
    return mqtt_profile::precisionLimit(available, owner.is_licensed || channelFileUsesPublicKey(channelFile, slot),
                                        available && channels.isEventChannel(slot));
}

bool saveMqtt(const MqttProfile &draft, const std::string &password, bool clearPassword) override
{
#if MESHTASTIC_EXCLUDE_MQTT
    (void)draft;
    (void)password;
    (void)clearPassword;
    return false;
#else
    if (!mqttCanSave())
        return false;
    const MqttProfile before = mqttProfile();
#if defined(MQTT_SUPPORTS_TLS) && MQTT_SUPPORTS_TLS
    constexpr bool tlsAvailable = true;
#else
    constexpr bool tlsAvailable = false;
#endif
    if (mqtt_profile::validate(draft, before, password, clearPassword, default_mqtt_address, bool(HAS_NETWORKING),
                               tlsAvailable) != mqtt_profile::Error::None)
        return false;
    MqttModuleStage next;
    if (!next.value)
        return false;
    auto &target = next.value->mqtt;
    const auto address = mqtt_profile::address(draft, default_mqtt_address);
    std::memset(target.address, 0, sizeof(target.address));
    std::memcpy(target.address, address.data(), address.size());
    std::memset(target.username, 0, sizeof(target.username));
    std::memcpy(target.username, draft.user.data(), draft.user.size());
    std::memset(target.root, 0, sizeof(target.root));
    std::memcpy(target.root, draft.root.data(), draft.root.size());
    if (draft.useDefaultAccount) {
        if (draft.user != default_mqtt_username || draft.proxy || !mqtt_profile::sameHost(draft.host, default_mqtt_address))
            return false;
        meshtastic_security::secure_zero(target.password, sizeof(target.password));
        static_assert(sizeof(default_mqtt_password) <= sizeof(target.password));
        std::memcpy(target.password, default_mqtt_password, sizeof(default_mqtt_password));
    } else if (clearPassword || !password.empty()) {
        meshtastic_security::secure_zero(target.password, sizeof(target.password));
        if (!password.empty())
            std::memcpy(target.password, password.data(), password.size());
    }
    target.enabled = draft.enabled;
    target.tls_enabled = draft.tls;
    target.encryption_enabled = draft.encryption;
    target.json_enabled = draft.json;
    target.proxy_to_client_enabled = draft.proxy;
    target.map_reporting_enabled = draft.report;
    if (draft.interval != before.interval || draft.precision != before.precision || draft.location != before.location) {
        target.has_map_report_settings = true;
        target.map_report_settings.publish_interval_secs = draft.interval;
        target.map_report_settings.position_precision = draft.precision;
        target.map_report_settings.should_report_location = draft.location;
    }
    next.value->has_mqtt = true;
    if (!nodeDB->saveProto(moduleConfigFileName, meshtastic_LocalModuleConfig_size, &meshtastic_LocalModuleConfig_msg,
                           next.value.get(), true))
        return false;
    restartAfterNetworkSave();
    return true;
#endif
}

bool saveRoute(unsigned slot, const ChannelRoute &route) override
{
#if MESHTASTIC_EXCLUDE_MQTT || USERPREFS_EVENT_MODE
    (void)slot;
    (void)route;
    return false;
#else
    if (!mqttCanSave() || route.revision != channels.channelRevision() || !mqttChannelSlot(slot))
        return false;
    const auto &current = channels.getByIndex(slot);
    const bool available = current.role != meshtastic_Channel_Role_DISABLED && current.has_settings;
    if (!mqtt_profile::validRoute(route, available, owner.is_licensed || channelFileUsesPublicKey(channelFile, slot),
                                  available && channels.isEventChannel(slot)))
        return false;
    MqttChannelStage next;
    if (!next.value || slot >= next.value->channels_count)
        return false;
    auto &settings = next.value->channels[slot].settings;
    settings.uplink_enabled = route.uplink;
    settings.downlink_enabled = route.downlink;
    if (!settings.has_module_settings)
        settings.module_settings = meshtastic_ModuleSettings_init_zero;
    settings.has_module_settings = true;
    settings.module_settings.position_precision = route.precision;
    if (!nodeDB->saveProto(channelFileName, meshtastic_ChannelFile_size, &meshtastic_ChannelFile_msg, next.value.get(), true))
        return false;
    restartAfterNetworkSave();
    return true;
#endif
}
