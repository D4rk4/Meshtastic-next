    bool radioValid(const meshtastic_Config_LoRaConfig &candidate) const
    {
        const auto *region = getRegion(candidate.region);
        if (!RadioLibInterface::instance || region->code != candidate.region ||
            region->code == meshtastic_Config_LoRaConfig_RegionCode_UNSET || !RadioInterface::checkConfigRegion(candidate))
            return false;
        if (candidate.use_preset && !region->supportsPreset(candidate.modem_preset))
            return false;
        const float bandwidth = candidate.use_preset ? modemPresetToBwKHz(candidate.modem_preset, region->wideLora)
                                                     : clampBandwidthKHz(bwCodeToKHz(candidate.bandwidth));
        const float width = region->profile->spacing + region->profile->padding * 2 + bandwidth / 1000;
        if (!(bandwidth > 0) || !(region->freqEnd - region->freqStart >= width))
            return false;
        const auto count = RadioInterface::frequencySlotCount(candidate);
        if (!count || (candidate.channel_num > count && !candidate.override_frequency))
            return false;
        const auto channel = channels.getNumChannels() ? channels.getName(channels.getPrimaryIndex()) : "";
        const auto number = RadioInterface::resolveFrequencySlot(candidate, channel);
        const float center = (candidate.override_frequency ? candidate.override_frequency :
                              region->freqStart + bandwidth / 2000 + region->profile->padding + (number - 1) * width) +
                             candidate.frequency_offset;
        return center - bandwidth / 2000 >= region->freqStart && center + bandwidth / 2000 <= region->freqEnd;
    }

    meshtastic_Config_LoRaConfig radioForRegion(const RegionInfo &region) const
    {
        auto candidate = config.lora;
        candidate.region = region.code;
        if (candidate.use_preset && !region.supportsPreset(candidate.modem_preset))
            candidate.modem_preset = region.getDefaultPreset();
        if (candidate.channel_num > RadioInterface::frequencySlotCount(candidate))
            candidate.channel_num = 0;
        if (config.lora.region == meshtastic_Config_LoRaConfig_RegionCode_UNSET)
            candidate.tx_enabled = false;
        if (region.dutyCycle < 100)
            candidate.ignore_mqtt = true;
        return candidate;
    }

    const RegionInfo *radioRegionChoice(unsigned index) const
    {
        for (const auto *region = regions; region->code != meshtastic_Config_LoRaConfig_RegionCode_UNSET; ++region) {
            if (!radioValid(radioForRegion(*region)))
                continue;
            if (!index--)
                return region;
        }
        return nullptr;
    }

    bool radioSaveConfig(const meshtastic_Config_LoRaConfig &candidate)
    {
        const auto previous = config.lora;
        const bool previousHas = config.has_lora;
#if !MESHTASTIC_EXCLUDE_MQTT
        struct SavedMqtt {
            meshtastic_ModuleConfig_MQTTConfig value;
            ~SavedMqtt() { meshtastic_security::secure_zero(&value, sizeof(value)); }
        } mqttBefore{moduleConfig.mqtt};
        const bool hadMqtt = moduleConfig.has_mqtt;
        bool mqttChanged = false;
        if (candidate.region != previous.region) {
            mqttChanged = MQTT::applyRegionRootTopic(getRegion(candidate.region)->name);
            if (mqttChanged) {
                moduleConfig.has_mqtt = true;
                if (!nodeDB->saveProto(moduleConfigFileName, meshtastic_LocalModuleConfig_size,
                                       &meshtastic_LocalModuleConfig_msg, &moduleConfig)) {
                    moduleConfig.mqtt = mqttBefore.value;
                    moduleConfig.has_mqtt = hadMqtt;
                    return false;
                }
            }
        }
#endif
        config.lora = candidate;
        config.has_lora = true;
        if (!nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, &config)) {
            config.lora = previous;
            config.has_lora = previousHas;
#if !MESHTASTIC_EXCLUDE_MQTT
            if (mqttChanged) {
                moduleConfig.mqtt = mqttBefore.value;
                moduleConfig.has_mqtt = hadMqtt;
                nodeDB->saveProto(moduleConfigFileName, meshtastic_LocalModuleConfig_size,
                                  &meshtastic_LocalModuleConfig_msg, &moduleConfig);
            }
#endif
            return false;
        }
        nodeDB->resetRadioConfig();
        service->configChanged.notifyObservers(nullptr);
        nodeDB->refreshCommittedLoraSlot();
        return true;
    }

    bool radioSetChannel(Pref key, unsigned slot, const std::string &value)
    {
        if (slot >= channels.getNumChannels())
            return false;
        struct SavedFile {
            meshtastic_ChannelFile value;
            ~SavedFile() { meshtastic_security::secure_zero(&value, sizeof(value)); }
        } before{channelFile};
        struct SavedChannel {
            meshtastic_Channel value;
            ~SavedChannel() { meshtastic_security::secure_zero(&value, sizeof(value)); }
        } edited{channels.getByIndex(slot)};
        auto &channel = edited.value;
        const bool primary = channel.role == meshtastic_Channel_Role_PRIMARY;
        const bool disabled = channel.role == meshtastic_Channel_Role_DISABLED;
        if (key == Pref::ChannelName) {
            if (!radio_settings::text(value, sizeof(channel.settings.name) - 1, !disabled))
                return false;
            if (owner.is_licensed && strcasecmp(value.c_str(), Channels::adminChannel) == 0)
                return false;
            if (disabled) {
                channel = meshtastic_Channel_init_zero;
                channel.index = slot;
                channel.role = meshtastic_Channel_Role_SECONDARY;
                channel.has_settings = true;
            }
            std::memcpy(channel.settings.name, value.c_str(), value.size() + 1);
        } else if (key == Pref::ChannelKey) {
            if (disabled || value.empty())
                return !disabled && value.empty();
            radio_settings::Key parsed;
            if (!radio_settings::channelKey(value, primary, parsed) || (owner.is_licensed && parsed.size))
                return false;
            meshtastic_security::secure_zero(channel.settings.psk.bytes, sizeof(channel.settings.psk.bytes));
            channel.settings.psk.size = parsed.size;
            std::memcpy(channel.settings.psk.bytes, parsed.bytes.data(), parsed.size);
        } else if (key == Pref::ChannelMute) {
            bool muted;
            if (disabled || !radio_settings::onOff(value, muted))
                return false;
            if (!channel.settings.has_module_settings)
                channel.settings.module_settings = meshtastic_ModuleSettings_init_zero;
            channel.settings.has_module_settings = true;
            channel.settings.module_settings.is_muted = muted;
        } else if (key == Pref::ChannelDelete) {
            if (value == "Cancel")
                return true;
            if (value != "Delete" || primary)
                return false;
            if (disabled)
                return true;
            channel = meshtastic_Channel_init_zero;
            channel.index = slot;
            channel.role = meshtastic_Channel_Role_DISABLED;
        } else {
            return false;
        }
        channels.setChannel(channel);
        channels.onConfigChanged();
        for (unsigned i = 0; i < channels.getNumChannels(); ++i) {
            auto &item = channels.getByIndex(i);
            if (item.role != meshtastic_Channel_Role_DISABLED && item.settings.has_module_settings)
                item.settings.module_settings.position_precision = getPositionPrecisionForChannel(uint8_t(i));
        }
        if (!nodeDB->saveProto(channelFileName, meshtastic_ChannelFile_size, &meshtastic_ChannelFile_msg, &channelFile)) {
            channelFile = before.value;
            channels.onConfigChanged();
            return false;
        }
        service->configChanged.notifyObservers(nullptr);
        nodeDB->refreshCommittedLoraSlot();
        return true;
    }

    std::string setting(Pref key, unsigned slot) const override
    {
        if (redacted())
            return {};
        switch (key) {
        case Pref::ShortName: return owner.short_name;
        case Pref::LongName: return owner.long_name;
        case Pref::Region: return getRegion(config.lora.region)->name;
        case Pref::Preset: return DisplayFormatters::getModemPresetDisplayName(config.lora.modem_preset, false, config.lora.use_preset);
        case Pref::Slot: return std::to_string(config.lora.channel_num);
        case Pref::ChannelName:
            return slot < channels.getNumChannels() && channels.getByIndex(slot).role != meshtastic_Channel_Role_DISABLED
                       ? channels.getByIndex(slot).settings.name : "";
        case Pref::ChannelMute:
            return slot < channels.getNumChannels() && channels.getByIndex(slot).role != meshtastic_Channel_Role_DISABLED &&
                           channels.getByIndex(slot).settings.has_module_settings &&
                           channels.getByIndex(slot).settings.module_settings.is_muted ? "On" : "Off";
        case Pref::Wifi: return config.network.wifi_enabled ? "On" : "Off";
        case Pref::SSID: return config.network.wifi_ssid;
        case Pref::Mqtt: return moduleConfig.mqtt.enabled ? "On" : "Off";
        case Pref::Tx: return config.lora.tx_enabled ? "On" : "Off";
        default: return {};
        }
    }

    unsigned choices(Pref key) const override
    {
        if (key == Pref::Region) {
            unsigned count = 0;
            for (const auto *r = regions; r->code != meshtastic_Config_LoRaConfig_RegionCode_UNSET; ++r)
                count += radioValid(radioForRegion(*r));
            return count;
        }
        if (key == Pref::Preset) {
            const auto *region = getRegion(config.lora.region);
            return region->code == meshtastic_Config_LoRaConfig_RegionCode_UNSET ? 0 : region->getNumPresets();
        }
        if (key == Pref::ChannelMute || key == Pref::ChannelDelete || key == Pref::Wifi || key == Pref::Mqtt || key == Pref::Tx)
            return 2;
        return 0;
    }

    std::string choice(Pref key, unsigned index) const override
    {
        if (key == Pref::Region) {
            const auto *region = radioRegionChoice(index);
            return region ? region->name : "";
        }
        if (key == Pref::Preset) {
            const auto *region = getRegion(config.lora.region);
            if (index >= choices(key))
                return {};
            return DisplayFormatters::getModemPresetDisplayName(region->getAvailablePresets()[index], false, true);
        }
        if (index >= 2)
            return {};
        if (key == Pref::ChannelDelete)
            return index ? "Delete" : "Cancel";
        if (key == Pref::ChannelMute || key == Pref::Wifi || key == Pref::Mqtt || key == Pref::Tx)
            return index ? "On" : "Off";
        return {};
    }

    bool apply(Pref key, unsigned slot, const std::string &value) override
    {
        if (!nodeDB || !service || redacted() || screenLocked() || status().locked || config.security.is_managed)
            return false;
#if USERPREFS_EVENT_MODE
        if (key != Pref::ShortName && key != Pref::LongName && key != Pref::Mqtt)
            return false;
#endif
        if (key == Pref::ShortName || key == Pref::LongName) {
            const size_t max = key == Pref::ShortName ? sizeof(owner.short_name) - 1 : MAX_LONG_NAME_BYTES;
            if (!radio_settings::text(value, max))
                return false;
            const auto previous = owner;
            auto *target = key == Pref::ShortName ? owner.short_name : owner.long_name;
            std::memcpy(target, value.c_str(), value.size() + 1);
            if (!nodeDB->saveProto(deviceStateFileName, meshtastic_DeviceState_size, &meshtastic_DeviceState_msg, &devicestate)) {
                owner = previous;
                return false;
            }
            service->reloadOwner();
            return true;
        }
        if (key == Pref::ChannelName || key == Pref::ChannelKey || key == Pref::ChannelMute || key == Pref::ChannelDelete)
            return radioSetChannel(key, slot, value);
        if (key == Pref::Region || key == Pref::Preset || key == Pref::Slot || key == Pref::Tx) {
            auto candidate = config.lora;
            if (key == Pref::Region) {
                const RegionInfo *selected = nullptr;
                for (auto *r = regions; r->code != meshtastic_Config_LoRaConfig_RegionCode_UNSET; ++r)
                    if (value == r->name) { selected = r; break; }
                if (!selected)
                    return false;
                candidate = radioForRegion(*selected);
            } else if (key == Pref::Preset) {
                const auto *region = getRegion(candidate.region);
                bool found = false;
                for (unsigned i = 0; i < region->getNumPresets(); ++i) {
                    const auto preset = region->getAvailablePresets()[i];
                    if (value == DisplayFormatters::getModemPresetDisplayName(preset, false, true)) {
                        candidate.modem_preset = preset;
                        candidate.use_preset = true;
                        found = true;
                        break;
                    }
                }
                if (!found)
                    return false;
                if (candidate.channel_num > RadioInterface::frequencySlotCount(candidate))
                    candidate.channel_num = 0;
            } else if (key == Pref::Slot) {
                if (candidate.override_frequency || !radio_settings::slot(value, RadioInterface::frequencySlotCount(candidate),
                                                                            candidate.channel_num))
                    return false;
            } else {
                if (!radio_settings::onOff(value, candidate.tx_enabled))
                    return false;
                if (!candidate.tx_enabled)
                    return radioSaveConfig(candidate);
#if !(MESHTASTIC_EXCLUDE_PKI_KEYGEN || MESHTASTIC_EXCLUDE_PKI)
                if (!owner.is_licensed && (config.security.private_key.size != 32 || config.security.public_key.size != 32))
                    return false;
#endif
            }
            return radioValid(candidate) && radioSaveConfig(candidate);
        }
        if (key == Pref::Wifi || key == Pref::SSID || key == Pref::Password) {
            struct SavedNetwork {
                meshtastic_Config_NetworkConfig value;
                ~SavedNetwork() { meshtastic_security::secure_zero(&value, sizeof(value)); }
            } before{config.network};
            const bool hadNetwork = config.has_network;
            if (key == Pref::Wifi) {
                if (!radio_settings::onOff(value, config.network.wifi_enabled))
                    return false;
            } else if (key == Pref::SSID) {
                if (!radio_settings::text(value, sizeof(config.network.wifi_ssid) - 1))
                    return false;
                std::memcpy(config.network.wifi_ssid, value.c_str(), value.size() + 1);
            } else {
                if (value.empty())
                    return true;
                if (!radio_settings::wifiPassword(value))
                    return false;
                meshtastic_security::secure_zero(config.network.wifi_psk, sizeof(config.network.wifi_psk));
                if (value != "Open")
                    std::memcpy(config.network.wifi_psk, value.c_str(), value.size() + 1);
            }
            config.has_network = true;
            if (!nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, &config)) {
                config.network = before.value;
                config.has_network = hadNetwork;
                return false;
            }
            return true;
        }
        if (key == Pref::Mqtt) {
#if !MESHTASTIC_EXCLUDE_MQTT
            bool enabled;
            if (!radio_settings::onOff(value, enabled))
                return false;
            const bool previous = moduleConfig.mqtt.enabled, hadMqtt = moduleConfig.has_mqtt;
            moduleConfig.mqtt.enabled = enabled;
            moduleConfig.has_mqtt = true;
            if ((enabled && !MQTT::isValidConfig(moduleConfig.mqtt)) ||
                !nodeDB->saveProto(moduleConfigFileName, meshtastic_LocalModuleConfig_size, &meshtastic_LocalModuleConfig_msg,
                                   &moduleConfig)) {
                moduleConfig.mqtt.enabled = previous;
                moduleConfig.has_mqtt = hadMqtt;
                return false;
            }
            return true;
#else
            return false;
#endif
        }
        return false;
    }
