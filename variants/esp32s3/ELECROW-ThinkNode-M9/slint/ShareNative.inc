bool shareAvailable() const
{
    return nodeDB && !redacted() && !screenLocked() && !status().locked && !pairing();
}

bool shareEncode(ShareQr &out, const char *prefix, const pb_msgdesc_t *descriptor, const void *message)
{
    out.clear();
    constexpr size_t maxProto = meshtastic_ChannelSettings_size + meshtastic_Config_LoRaConfig_size + 4;
    static_assert(maxProto >= meshtastic_SharedContact_size);
    constexpr size_t maxUrl = 32 + ((maxProto + 2) / 3) * 4;
    share_detail::Scratch<uint8_t[maxProto]> payload;
    auto stream = pb_ostream_from_buffer(payload.value, sizeof(payload.value));
    if (!pb_encode(&stream, descriptor, message) || !stream.bytes_written)
        return false;
    share_detail::Scratch<char[maxUrl]> link;
    if (!share_detail::url(link.value, sizeof(link.value), prefix, payload.value, stream.bytes_written))
        return false;
    share_detail::Scratch<uint8_t[(57 * 57 + 7) / 8]> packed;
    const auto length = std::strlen(link.value);
    for (uint8_t version = 1; version <= 10; ++version) {
        QRCode qr{};
        if (lgfx_qrcode_initBytes(&qr, packed.value, version, ECC_LOW, reinterpret_cast<uint8_t *>(link.value),
                                  uint16_t(length)) == 0)
            return out.set(qr.size, packed.value, lgfx_qrcode_getBufferSize(version));
    }
    return false;
}

bool shareContact(ShareQr &out) override
{
    out.clear();
    if (!shareAvailable() || !nodeDB->getNodeNum() || owner.public_key.size != 32)
        return false;
    share_detail::Scratch<meshtastic_SharedContact> contact;
    contact.value.node_num = nodeDB->getNodeNum();
    contact.value.has_user = true;
    contact.value.user = owner;
    return shareEncode(out, "https://meshtastic.org/v/#", &meshtastic_SharedContact_msg, &contact.value);
}

bool shareChannel(unsigned slot, ShareQr &out) override
{
    out.clear();
#if USERPREFS_EVENT_MODE
    (void)slot;
    return false;
#else
    if (!shareAvailable() || config.security.is_managed || !config.has_lora ||
        config.lora.region == meshtastic_Config_LoRaConfig_RegionCode_UNSET || slot >= channels.getNumChannels())
        return false;
    const auto &selected = channels.getByIndex(slot);
    if (!selected.has_settings || selected.role == meshtastic_Channel_Role_DISABLED)
        return false;
    const unsigned primaryIndex = channels.getPrimaryIndex();
    if (primaryIndex >= channels.getNumChannels())
        return false;
    const auto &primary = channels.getByIndex(primaryIndex);
    if (!primary.has_settings || primary.role != meshtastic_Channel_Role_PRIMARY)
        return false;
    share_detail::Scratch<meshtastic_ChannelSet> shared;
    shared.value.settings_count = 1;
    shared.value.settings[0] = selected.settings;
    shared.value.has_lora_config = true;
    shared.value.lora_config = config.lora;
    if (slot != primaryIndex) {
        if (!shared.value.settings[0].psk.size)
            shared.value.settings[0].psk = primary.settings.psk;
        if (!config.lora.override_frequency) {
            if (!RadioInterface::frequencySlotCount(config.lora))
                return false;
            const auto resolved = RadioInterface::resolveFrequencySlot(config.lora, channels.getName(primaryIndex));
            if (!resolved || resolved > UINT16_MAX)
                return false;
            shared.value.lora_config.channel_num = uint16_t(resolved);
        }
    }
    return shareEncode(out, "https://meshtastic.org/e/#", &meshtastic_ChannelSet_msg, &shared.value);
#endif
}

bool generateChannelKey(unsigned slot) override
{
#if USERPREFS_EVENT_MODE
    (void)slot;
    return false;
#else
    if (!shareAvailable() || !service || config.security.is_managed || owner.is_licensed || slot >= channels.getNumChannels())
        return false;
    const auto &channel = channels.getByIndex(slot);
    if (!channel.has_settings || channel.role == meshtastic_Channel_Role_DISABLED)
        return false;
    share_detail::Scratch<uint8_t[32]> random;
    if (!HardwareRNG::fill(random.value, sizeof(random.value)))
        return false;
    share_detail::Scratch<char[65]> text;
    static constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < sizeof(random.value); ++i) {
        text.value[2 * i] = hex[random.value[i] >> 4];
        text.value[2 * i + 1] = hex[random.value[i] & 15];
    }
    std::string value(text.value, 64);
    const bool ok = apply(Pref::ChannelKey, slot, value);
    share_detail::wipe(value.data(), value.size());
    return ok;
#endif
}
