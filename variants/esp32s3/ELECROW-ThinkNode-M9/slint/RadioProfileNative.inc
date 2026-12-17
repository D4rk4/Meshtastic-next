RadioProfile radioProfile() const override
{
    RadioProfile profile;
    if (redacted() || !nodeDB)
        return profile;
    const auto &radio = config.lora;
    const auto *region = getRegion(radio.region);
    profile.hopLimit = radio.hop_limit;
    profile.bandwidth = radio.bandwidth;
    profile.spreadFactor = radio.spread_factor;
    profile.codingRate = radio.coding_rate;
    profile.txPower = radio.tx_power;
    profile.usePreset = radio.use_preset;
    profile.ignoreMqtt = radio.ignore_mqtt;
    profile.configOkToMqtt = radio.config_ok_to_mqtt;
    profile.boostedGain = radio.sx126x_rx_boosted_gain;
    profile.boostedSupported = RadioLibInterface::instance && radioType == LR1110_RADIO;
#ifdef LR11X0_FORCE_HP_PA
    profile.minPower = -9;
#endif
#ifdef LR1110_MAX_POWER
    profile.maxPower = LR1110_MAX_POWER;
#endif
    profile.maxPower = std::min<int32_t>(profile.maxPower, region->powerLimit ? region->powerLimit : 17);
    if (profile.usePreset) {
        float bw = 0;
        uint8_t sf = 0, cr = 0;
        modemPresetToParams(radio.modem_preset, region->wideLora, bw, sf, cr);
        if (!radio_profile::bandwidth(profile.bandwidth))
            profile.bandwidth = bwKHzToCode(bw);
        if (profile.spreadFactor < 5 || profile.spreadFactor > 12)
            profile.spreadFactor = sf;
        if (profile.codingRate < 4 || profile.codingRate > 8)
            profile.codingRate = cr;
    }
    profile.revision = radio_profile::revision(profile, unsigned(radio.region), unsigned(radio.modem_preset));
    return profile;
}

PositionProfile positionProfile() const override
{
    PositionProfile profile;
    if (redacted())
        return profile;
    const auto &position = config.position;
    profile.smartEnabled = position.position_broadcast_smart_enabled;
    profile.fixed = position.fixed_position;
#if !MESHTASTIC_EXCLUDE_GPS
    profile.gpsAvailable = bool(gps);
#endif
    profile.smartDistance = position.broadcast_smart_minimum_distance;
    profile.smartInterval = position.broadcast_smart_minimum_interval_secs;
    profile.broadcastInterval = position.position_broadcast_secs;
    profile.gpsInterval = position.gps_update_interval;
    profile.gpsMode = unsigned(position.gps_mode);
    profile.flags = position.position_flags;
    uint8_t channel;
    if (findPositionChannel(channel) && channels.isDefaultChannel(channel)) {
        profile.minSmartInterval = min_default_broadcast_smart_minimum_interval_secs;
        profile.minBroadcastInterval = min_default_broadcast_interval_secs;
    }
#if USERPREFS_EVENT_MODE
    profile.minSmartInterval = std::max<uint32_t>(profile.minSmartInterval, 300);
#endif
    profile.revision = radio_profile::revision(profile);
    return profile;
}

bool saveRadio(const RadioProfile &value) override
{
    if (!writable() || !service || !RadioLibInterface::instance || radioType != LR1110_RADIO)
        return false;
#if USERPREFS_EVENT_MODE
    return false;
#endif
    const auto before = radioProfile();
    if (value.revision != before.revision)
        return false;
    auto candidate = config.lora;
    if (!radio_profile::mergeRadio(value, before, before.minPower, before.maxPower, before.boostedSupported, candidate))
        return false;
    if (radio_profile::sameRadio(value, before))
        return true;
    return radioValid(candidate) && radioSaveConfig(candidate);
}

bool savePosition(const PositionProfile &value) override
{
    if (!writable() || !service)
        return false;
    const auto before = positionProfile();
    if (value.revision != before.revision)
        return false;
    auto candidate = config.position;
    if (!radio_profile::mergePosition(value, before, before.minSmartInterval, before.minBroadcastInterval, candidate))
        return false;
    if (radio_profile::samePosition(value, before))
        return true;
    const auto previous = config.position;
    const bool previousHas = config.has_position;
    const bool disable = previous.gps_mode == meshtastic_Config_PositionConfig_GpsMode_ENABLED &&
                         candidate.gps_mode != meshtastic_Config_PositionConfig_GpsMode_ENABLED;
    const bool clearPosition = disable && !previous.fixed_position;
    const auto oldLocal = localPosition;
    const bool oldWasLocal = nodeDB->hasLocalPositionSinceBoot();
    const auto own = nodeDB->getNodeNum();
    meshtastic_PositionLite oldCached{};
    const bool hadCached = clearPosition && nodeDB->copyNodePosition(own, oldCached);
    config.position = candidate;
    config.has_position = true;
    if (clearPosition) {
        nodeDB->clearLocalPosition();
    }
    const bool nodesSaved = !clearPosition || nodeDB->saveM9Nodes();
    const bool configSaved =
        nodesSaved && nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, &config);
    if (!configSaved) {
        config.position = previous;
        config.has_position = previousHas;
        if (clearPosition) {
            if (hadCached)
                nodeDB->updatePosition(own, TypeConversions::ConvertToPosition(oldCached), RX_SRC_RADIO);
            if (oldWasLocal)
                nodeDB->setLocalPosition(oldLocal);
            else
                localPosition = oldLocal;
            nodeDB->saveM9Nodes();
        }
        return false;
    }
#if !MESHTASTIC_EXCLUDE_GPS
    if (gps && previous.gps_mode != candidate.gps_mode) {
        if (candidate.gps_mode == meshtastic_Config_PositionConfig_GpsMode_ENABLED) {
            if (getRegion(config.lora.region)->code != meshtastic_Config_LoRaConfig_RegionCode_UNSET && !gps->isEnabled())
                gps->enable();
        } else if (gps->isEnabled()) {
            gps->disable();
        }
    }
#endif
    if (clearPosition)
        pending.note(own);
    dirty = true;
    return true;
}
