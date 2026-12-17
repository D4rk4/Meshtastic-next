static constexpr const char *invitePinPath = "/prefs/m9-invite-pins";
struct InvitePin {
    uint32_t node = 0;
    invite::Key key{};
};
struct InvitePins {
    uint32_t magic = 0x314e5049;
    invite::Key local{};
    InvitePin entries[8]{};
    uint8_t digest[32]{};
};
InvitePins invitePins{};
invite::Session inviteSession{*this};
uint32_t invitePinSweep = 0;

static void inviteDigest(const void *p, size_t size, uint8_t *digest, size_t digestSize)
{
    SHA256 sha;
    sha.update(p, size);
    sha.finalize(digest, digestSize);
}
static std::string inviteFingerprint(const uint8_t *key)
{
    uint8_t hash[16]{};
    inviteDigest(key, 32, hash, sizeof(hash));
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string text(32, '0');
    for (unsigned i = 0; i < sizeof(hash); ++i) {
        text[i * 2] = hex[hash[i] >> 4];
        text[i * 2 + 1] = hex[hash[i] & 15];
    }
    return text;
}
void loadInvitePins()
{
#ifdef FSCom
    InvitePins loaded{};
    bool ok = false;
    {
        concurrency::LockGuard guard(spiLock);
        auto file = FSCom.open(invitePinPath, FILE_O_READ);
        if (file) {
            ok = file.size() == sizeof(loaded) &&
                 file.read(reinterpret_cast<uint8_t *>(&loaded), sizeof(loaded)) == sizeof(loaded);
            file.close();
        }
    }
    uint8_t digest[32]{};
    inviteDigest(&loaded, offsetof(InvitePins, digest), digest, sizeof(digest));
    if (ok && loaded.magic == 0x314e5049 && !std::memcmp(loaded.digest, digest, sizeof(digest)))
        invitePins = loaded;
#endif
}
bool saveInvitePins(InvitePins &pins)
{
#ifdef FSCom
    inviteDigest(&pins, offsetof(InvitePins, digest), pins.digest, sizeof(pins.digest));
    {
        concurrency::LockGuard guard(spiLock);
        FSCom.mkdir("/prefs");
    }
    SafeFile file(invitePinPath, true);
    const size_t size = file.write(reinterpret_cast<const uint8_t *>(&pins), sizeof(pins));
    return file.close() && size == sizeof(pins);
#else
    (void)pins;
    return false;
#endif
}

uint32_t now() const override
{
    return ticks();
}
uint32_t self() const override
{
    return nodeDB ? nodeDB->getNodeNum() : 0;
}
bool random(uint8_t *bytes, size_t size) override
{
    return HardwareRNG::fill(bytes, size);
}
uint64_t revision(const invite::Offer &offer) const override
{
    SHA256 sha;
    sha.update(offer.name, sizeof(offer.name));
    sha.update(offer.psk.data(), offer.psk.size());
    sha.update(&offer.pskSize, sizeof(offer.pskSize));
    auto add32 = [&](uint32_t value) {
        uint8_t bytes[4];
        for (unsigned i = 0; i < sizeof(bytes); ++i)
            bytes[i] = uint8_t(value >> (8 * i));
        sha.update(bytes, sizeof(bytes));
    };
    add32(offer.id);
    add32(offer.channelNum);
    add32(offer.aead);
    add32(offer.radio.region);
    add32(offer.radio.preset);
    add32(offer.radio.bandwidth);
    add32(offer.radio.spread);
    add32(offer.radio.coding);
    add32(offer.radio.slot);
    add32(offer.radio.offset);
    add32(offer.radio.frequency);
    add32(offer.radio.usePreset);
    uint8_t digest[8]{};
    sha.finalize(digest, sizeof(digest));
    uint64_t value = 0;
    for (unsigned i = 0; i < sizeof(digest); ++i)
        value |= uint64_t(digest[i]) << (8 * i);
    return value ? value : 1;
}
bool verified(uint32_t peer, invite::Key &key) const override
{
    if (!nodeDB || owner.public_key.size != 32 || std::memcmp(invitePins.local.data(), owner.public_key.bytes, 32))
        return false;
    const auto *node = nodeDB->getMeshNode(peer);
    if (!node || node->public_key.size != 32 || nodeInfoLiteIsIgnored(node) || nodeInfoLiteIsUnmessagable(node))
        return false;
    for (const auto &pin : invitePins.entries)
        if (pin.node == peer && !std::memcmp(pin.key.data(), node->public_key.bytes, 32)) {
            key = pin.key;
            return true;
        }
    return false;
}
bool inviteVerified(uint32_t peer) const override
{
    invite::Key key{};
    return verified(peer, key);
}
bool inviteFingerprints(uint32_t peer, std::string &own, std::string &remote) const override
{
    own.clear();
    remote.clear();
    if (!shareAvailable() || !nodeDB || owner.public_key.size != 32 || peer == self())
        return false;
    const auto *node = nodeDB->getMeshNode(peer);
    if (!node || node->public_key.size != 32 || nodeInfoLiteIsIgnored(node))
        return false;
    own = inviteFingerprint(owner.public_key.bytes);
    remote = inviteFingerprint(node->public_key.bytes);
    return true;
}
bool inviteVerify(uint32_t peer, const std::string &shownOwn, const std::string &shownRemote) override
{
    if (!writable())
        return false;
    std::string own, remote;
    if (!inviteFingerprints(peer, own, remote) || own != shownOwn || remote != shownRemote)
        return false;
    const auto *node = nodeDB->getMeshNode(peer);
    if (!node || node->public_key.size != 32)
        return false;
    invite::Key shownKey{};
    invite::Key shownLocal{};
    std::memcpy(shownKey.data(), node->public_key.bytes, shownKey.size());
    std::memcpy(shownLocal.data(), owner.public_key.bytes, shownLocal.size());
    if (inviteFingerprint(shownKey.data()) != shownRemote || inviteFingerprint(shownLocal.data()) != shownOwn)
        return false;
    InvitePins next = invitePins;
    if (std::memcmp(next.local.data(), owner.public_key.bytes, 32)) {
        next = {};
        next.local = shownLocal;
    }
    InvitePin *slot = nullptr;
    for (auto &pin : next.entries)
        if (pin.node == peer) {
            slot = &pin;
            break;
        }
    if (!slot)
        for (auto &pin : next.entries)
            if (!pin.node) {
                slot = &pin;
                break;
            }
    if (!slot)
        return false;
    slot->node = peer;
    slot->key = shownKey;
    node = nodeDB->getMeshNode(peer);
    if (!node || node->public_key.size != shownKey.size() ||
        std::memcmp(node->public_key.bytes, shownKey.data(), shownKey.size()) || owner.public_key.size != shownLocal.size() ||
        std::memcmp(owner.public_key.bytes, shownLocal.data(), shownLocal.size()))
        return false;
    if (!saveInvitePins(next))
        return false;
    node = nodeDB->getMeshNode(peer);
    if (!node || node->public_key.size != shownKey.size() ||
        std::memcmp(node->public_key.bytes, shownKey.data(), shownKey.size()) || owner.public_key.size != shownLocal.size() ||
        std::memcmp(owner.public_key.bytes, shownLocal.data(), shownLocal.size())) {
        *slot = {};
        saveInvitePins(next);
        invitePins = next;
        inviteSession.forget(peer);
        return false;
    }
    invitePins = next;
    return true;
}
bool inviteForget(uint32_t peer) override
{
    if (!writable())
        return false;
    InvitePins next = invitePins;
    for (auto &pin : next.entries) {
        if (pin.node == peer && peer) {
            pin = {};
            if (!saveInvitePins(next))
                return false;
            invitePins = next;
            inviteSession.forget(peer);
            return true;
        }
    }
    return false;
}
void reconcileInvitePins()
{
    if (!nodeDB || owner.public_key.size != 32)
        return;
    InvitePins next = invitePins;
    bool changed = false;
    const bool localChanged = std::memcmp(next.local.data(), owner.public_key.bytes, 32) != 0;
    for (auto &pin : next.entries) {
        if (!pin.node)
            continue;
        const auto *node = nodeDB->getMeshNode(pin.node);
        if (localChanged || (node && (node->public_key.size != 32 || std::memcmp(pin.key.data(), node->public_key.bytes, 32)))) {
            inviteSession.forget(pin.node);
            pin = {};
            changed = true;
        }
    }
    if (changed) {
        if (localChanged)
            std::memcpy(next.local.data(), owner.public_key.bytes, 32);
        saveInvitePins(next);
        invitePins = next;
    }
}
static uint32_t inviteFloat(float value)
{
    uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}
bool inviteRadio(invite::Radio &radio) const
{
    if (!config.has_lora || config.lora.region == meshtastic_Config_LoRaConfig_RegionCode_UNSET ||
        !std::isfinite(config.lora.override_frequency) || !std::isfinite(config.lora.frequency_offset) ||
        channels.getPrimaryIndex() >= channels.getNumChannels())
        return false;
    const auto &primary = channels.getByIndex(channels.getPrimaryIndex());
    if (!primary.has_settings || primary.role != meshtastic_Channel_Role_PRIMARY ||
        !RadioInterface::frequencySlotCount(config.lora))
        return false;
    const auto &lora = config.lora;
    radio = {};
    radio.region = lora.region;
    if (lora.use_preset) {
        float bandwidth = 0;
        uint8_t spread = 0, coding = 0;
        modemPresetToParams(lora.modem_preset, getRegion(lora.region)->wideLora, bandwidth, spread, coding);
        if (lora.coding_rate >= 5 && lora.coding_rate <= 8 && lora.coding_rate > coding)
            coding = lora.coding_rate;
        radio.bandwidth = bwKHzToCode(bandwidth);
        radio.spread = spread;
        radio.coding = coding;
    } else {
        radio.bandwidth = bwKHzToCode(clampBandwidthKHz(bwCodeToKHz(lora.bandwidth)));
        radio.spread = lora.spread_factor;
        radio.coding = lora.coding_rate;
    }
    radio.offset = inviteFloat(lora.frequency_offset == 0 ? 0.0f : lora.frequency_offset);
    radio.frequency = inviteFloat(lora.override_frequency == 0 ? 0.0f : lora.override_frequency);
    if (!lora.override_frequency) {
        radio.slot = RadioInterface::resolveFrequencySlot(lora, channels.getName(channels.getPrimaryIndex()));
        if (!radio.slot)
            return false;
    }
    return true;
}
invite::Error prepare(unsigned slot, invite::Offer &out) const override
{
#if USERPREFS_EVENT_MODE || MESHTASTIC_EXCLUDE_PKI
    (void)slot;
    (void)out;
    return invite::Error::Unavailable;
#else
    if (!writable() || !service || !router || !config.lora.tx_enabled || owner.is_licensed ||
        config.security.private_key.size != 32)
        return invite::Error::Unavailable;
    if (slot >= channels.getNumChannels())
        return invite::Error::InvalidChannel;
    const auto &channel = channels.getByIndex(slot);
    if (!channel.has_settings || channel.role == meshtastic_Channel_Role_DISABLED)
        return invite::Error::InvalidChannel;
    const auto &settings = channel.settings;
    if (channel.role != meshtastic_Channel_Role_PRIMARY && !settings.psk.size)
        return invite::Error::InheritedKey;
    if ((settings.psk.size != 16 && settings.psk.size != 32) || channels.usesPublicKey(slot))
        return invite::Error::InvalidChannel;
    if (!inviteRadio(out.radio))
        return invite::Error::Incompatible;
    const char *name = channels.getName(slot);
    if (!name || !radio_settings::text(name, sizeof(out.name) - 1))
        return invite::Error::InvalidChannel;
    std::memcpy(out.name, name, std::strlen(name) + 1);
    out.pskSize = settings.psk.size;
    std::memcpy(out.psk.data(), settings.psk.bytes, out.pskSize);
    out.id = settings.id;
    out.channelNum = settings.channel_num;
    out.aead = settings.use_aead;
    return invite::Error::None;
#endif
}
invite::Error inspect(const invite::Offer &offer, unsigned &slot) const override
{
#if USERPREFS_EVENT_MODE || MESHTASTIC_EXCLUDE_PKI
    (void)offer;
    (void)slot;
    return invite::Error::Unavailable;
#else
    if (!nodeDB || !service || config.security.is_managed || rebootAtMsec || shutdownAtMsec || !config.lora.tx_enabled ||
        owner.is_licensed || config.security.private_key.size != 32)
        return invite::Error::Unavailable;
    invite::Radio radio{};
    if (!inviteRadio(radio) || !invite::sameRadio(offer.radio, radio))
        return invite::Error::Incompatible;
    if (!invite::validOffer(offer) || !radio_settings::text(offer.name, sizeof(offer.name) - 1))
        return invite::Error::InvalidChannel;
    CryptoKey offeredKey{};
    offeredKey.length = offer.pskSize;
    std::memcpy(offeredKey.bytes, offer.psk.data(), offer.pskSize);
    const bool publicKey = cryptoKeyIsPublic(offeredKey);
    invite::wipe(&offeredKey, sizeof(offeredKey));
    if (publicKey)
        return invite::Error::InvalidChannel;
    slot = 255;
    const unsigned primary = channels.getPrimaryIndex();
    for (unsigned i = 0; i < channels.getNumChannels(); ++i) {
        const auto &c = channels.getByIndex(i);
        if (c.role == meshtastic_Channel_Role_DISABLED) {
            if (i != primary && slot == 255)
                slot = i;
            continue;
        }
        if (!c.has_settings)
            continue;
        const auto *name = channels.getName(i);
        if (name && !strcasecmp(name, offer.name)) {
            CryptoKey existing = channels.getKey(i);
            const bool duplicate = existing.length == offer.pskSize &&
                                   !std::memcmp(existing.bytes, offer.psk.data(), offer.pskSize) &&
                                   c.settings.use_aead == offer.aead;
            invite::wipe(&existing, sizeof(existing));
            if (duplicate)
                return invite::Error::Duplicate;
            return invite::Error::Conflict;
        }
    }
    return slot == 255 ? invite::Error::NoSlot : invite::Error::None;
#endif
}
invite::Error persist(const invite::Offer &offer, unsigned slot) override
{
    if (!writable())
        return invite::Error::Unavailable;
    unsigned fresh = 255;
    const auto check = inspect(offer, fresh);
    if (check != invite::Error::None)
        return check;
    if (fresh != slot || slot == channels.getPrimaryIndex())
        return invite::Error::NoSlot;
    struct FileScratch {
        meshtastic_ChannelFile file{};
        ~FileScratch() { meshtastic_security::secure_zero(&file, sizeof(file)); }
    } candidate, readback;
    candidate.file = channelFile;
    auto &c = candidate.file.channels[slot];
    c = meshtastic_Channel_init_zero;
    c.index = slot;
    c.role = meshtastic_Channel_Role_SECONDARY;
    c.has_settings = true;
    std::memcpy(c.settings.name, offer.name, sizeof(c.settings.name));
    c.settings.psk.size = offer.pskSize;
    std::memcpy(c.settings.psk.bytes, offer.psk.data(), offer.pskSize);
    c.settings.id = offer.id;
    c.settings.channel_num = offer.channelNum;
    c.settings.use_aead = offer.aead;
    c.settings.uplink_enabled = false;
    c.settings.downlink_enabled = false;
    if (!nodeDB->saveProto(channelFileName, meshtastic_ChannelFile_size, &meshtastic_ChannelFile_msg, &candidate.file, true))
        return invite::Error::Storage;
    if (nodeDB->loadProto(channelFileName, meshtastic_ChannelFile_size, sizeof(readback.file), &meshtastic_ChannelFile_msg,
                          &readback.file) != LoadFileResult::LOAD_SUCCESS)
        return invite::Error::Storage;
    share_detail::Scratch<uint8_t[meshtastic_ChannelFile_size]> expected, actual;
    const size_t expectedSize =
        pb_encode_to_bytes(expected.value, sizeof(expected.value), &meshtastic_ChannelFile_msg, &candidate.file);
    const size_t actualSize = pb_encode_to_bytes(actual.value, sizeof(actual.value), &meshtastic_ChannelFile_msg, &readback.file);
    if (!expectedSize || expectedSize != actualSize || std::memcmp(expected.value, actual.value, expectedSize))
        return invite::Error::Storage;
    channelFile = readback.file;
    channels.onConfigChanged();
    service->configChanged.notifyObservers(nullptr);
    nodeDB->refreshCommittedLoraSlot();
    return invite::Error::None;
}
bool send(uint32_t peer, const invite::Key &key, const uint8_t *bytes, size_t size) override
{
    invite::Key trusted{};
    if (!service || !router || !config.lora.tx_enabled || owner.is_licensed || !verified(peer, trusted) || trusted != key ||
        !size || size > meshtastic_Constants_DATA_PAYLOAD_LEN)
        return false;
    auto *packet = router->allocForSending();
    if (!packet)
        return false;
    packet->to = peer;
    packet->channel = 0;
    packet->pki_encrypted = true;
    packet->public_key.size = 32;
    std::memcpy(packet->public_key.bytes, key.data(), 32);
    packet->hop_limit = Default::getConfiguredOrDefaultHopLimit(config.lora.hop_limit);
    packet->want_ack = true;
    packet->decoded.portnum = meshtastic_PortNum_PRIVATE_APP;
    packet->decoded.dest = peer;
    packet->decoded.payload.size = size;
    std::memcpy(packet->decoded.payload.bytes, bytes, size);
    return service->sendToMesh(packet, RX_SRC_LOCAL, false) == ERRNO_OK;
}
invite::View inviteStatus() const override
{
    const auto view = inviteSession.view();
    if (view.state != invite::State::Idle && (redacted() || screenLocked() || status().locked || pairing()))
        return {};
    return view;
}
uint64_t inviteRevision(unsigned slot) const override
{
    invite::Offer offer{};
    const auto error = prepare(slot, offer);
    const uint64_t token = error == invite::Error::None && invite::validOffer(offer) ? revision(offer) : 0;
    invite::wipe(&offer, sizeof(offer));
    return token;
}
bool inviteStart(unsigned slot, uint32_t peer, uint64_t token) override
{
    return inviteSession.start(slot, peer, token);
}
bool inviteRespond(bool accept, uint64_t generation) override
{
    return writable() && inviteSession.respond(accept, generation);
}
void inviteReceive(const meshtastic_MeshPacket &packet)
{
    invite::Key key{};
    if (packet.public_key.size != key.size() || packet.via_mqtt ||
        packet.transport_mechanism != meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA)
        return;
    std::memcpy(key.data(), packet.public_key.bytes, key.size());
    inviteSession.receive(packet.from, packet.to, packet.pki_encrypted, key, packet.decoded.payload.bytes,
                          packet.decoded.payload.size);
    dirty = true;
}
