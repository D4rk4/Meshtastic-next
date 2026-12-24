#ifdef M9_SLINT
#include "BluetoothStatus.h"
#include "DisplayFormatters.h"
#include "FlipCtl.h"
#include "GPSStatus.h"
#include "MeshWork.h"
#include "MessageStore.h"
#include "PowerFSM.h"
#include "PowerStatus.h"
#include "SafeFile.h"
#include "UptimeClock.h"
#include "WaypointStore.h"
#include "airtime.h"
#include "concurrency/LockGuard.h"
#include "concurrency/OSThread.h"
#include "configuration.h"
#include "gps/GPS.h"
#include "gps/RTC.h"
#include "lgfx/utility/lgfx_qrcode.h"
#include "main.h"
#include "mesh/Channels.h"
#include "mesh/Default.h"
#include "mesh/HardwareRNG.h"
#include "mesh/M9PrivateInvite.h"
#include "mesh/MeshRadio.h"
#include "mesh/MeshService.h"
#include "mesh/PositionPrecision.h"
#include "mesh/RadioInterface.h"
#include "mesh/RadioLibInterface.h"
#include "mesh/Router.h"
#include "mesh/Throttle.h"
#include "mesh/TypeConversions.h"
#include "mesh/mesh-pb-constants.h"
#include "mesh/wifi/WiFiEnterprise.h"
#include "mesh/wifi/WiFiEnterpriseCa.h"
#include "mesh/wifi/WiFiNetworkScan.h"
#include "meshUtils.h"
#include "meshtastic/admin.pb.h"
#include "meshtastic/apponly.pb.h"
#include "meshtastic/cannedmessages.pb.h"
#include "modules/ExternalNotificationModule.h"
#include "modules/NodeInfoModule.h"
#include "modules/TraceRouteModule.h"
#include "pb_common.h"
#include "pb_encode.h"
#include "security/LockdownDisplay.h"
#include "security/SecureZero.h"
#include "slint/Atlas.h"
#include "slint/InviteProtocol.h"
#include "slint/NodeUpdates.h"
#include "slint/Panel.h"
#include "slint/Share.h"
#include "slint/Tools.h"
#include "slint/Translations.h"
#include "slint/VectorMap.h"
#if !MESHTASTIC_EXCLUDE_MQTT
#include "mqtt/MQTT.h"
#endif
#include "FSCommon.h"
#include "SPILock.h"
#include "slint/IdentityFile.h"
#include "slint/LegacyLog.h"
#include "slint/UiProfile.h"
#include <Curve25519.h>
#include <SD.h>
#include <SHA256.h>
#include <algorithm>
#include <mbedtls/base64.h>
#include <vector>
#if !MESHTASTIC_EXCLUDE_RTTTL
#include "meshtastic/rtttl.pb.h"
extern meshtastic_RTTTLConfig rtttlConfig;
#endif
#include "slint/MapTransferNative.inc"
#include <Wire.h>
#include <bitset>
#include <cmath>
#include <cstring>
#include <strings.h>

namespace flipctl
{
uint32_t ticks()
{
    return millis();
}

namespace
{
class Native final : public Mesh, public concurrency::OSThread, public invite::Host
{
    LCD lcd;
    VectorMap map;
    std::unique_ptr<MapTransferNative> transfer;
    NodeStore::Records peers;
    std::vector<M9ChatSummary, NodeStoreAllocator<M9ChatSummary>> recent;
    mutable ChatHistory selectedChat;
    mutable uint32_t cachedChat = UINT32_MAX, cachedChatRevision = 0;
    std::vector<std::string> replies;
    uint32_t recipient = 0, lastKey = 0, lastSync = 0;
    Unread unread;
    bool latestVisible = false;
    const char *lastSendError = "Send failed";
    AccessGate gate;
    Panel current = Panel::Home;
    bool lit = false, dirty = true;
    mutable char battery[12]{};
    tools::PacketLog packets;
    tools::ActiveTools active;
    uint32_t chatRevision = 0, peakRender = 0, peakFlush = 0, peakMap = 0;

    NodeUpdates pending;
    uint32_t lastSweep = 0, nodeVersion = 1, chatOwner = 0;
    uint8_t chatChannels = 0;

    void syncNode(const meshtastic_NodeInfoLite *node, uint32_t own)
    {
        auto &dst = peers[node->num];
        const bool present = dst.id != 0;
        const bool located = dst.position.hasCoordinates();
        const int hops = node->has_hops_away ? node->hops_away : -1;
        const bool reordered = !present || dst.lastHeard != node->last_heard || dst.hopsAway != hops ||
                               dst.hasKey != (node->public_key.size == 32) || dst.channel != node->channel ||
                               dst.favorite != nodeInfoLiteIsFavorite(node) || dst.unknown == nodeInfoLiteHasUser(node) ||
                               strcmp(dst.user.short_name, node->short_name) || strcmp(dst.user.long_name, node->long_name);
        dst.id = node->num;
        dst.stale = false;
        dst.lastHeard = node->last_heard;
        dst.channel = node->channel;
        dst.unknown = !nodeInfoLiteHasUser(node);
        if (!tools::freshSignal(dst.signalValid, dst.signalAt, ticks())) {
            dst.signalValid = false;
            dst.rssi = 0;
            dst.snr = 0;
        }
        dst.hopsAway = hops;
        dst.unmessagable = nodeInfoLiteIsUnmessagable(node);
        strlcpy(dst.user.short_name, node->short_name, sizeof(dst.user.short_name));
        strlcpy(dst.user.long_name, node->long_name, sizeof(dst.user.long_name));
        dst.user.publicKeySize = node->public_key.size;
        dst.hasKey = node->public_key.size == 32;
        uint32_t hash = 2166136261U;
        for (unsigned i = 0; i < node->public_key.size; ++i)
            hash = (hash ^ node->public_key.bytes[i]) * 16777619U;
        dst.user.publicKeyHash = hash;
        meshtastic_PositionLite pos{};
        nodeDB->copyNodePosition(dst.id, pos);
        dst.position.latitude = pos.latitude_i;
        dst.position.longitude = pos.longitude_i;
        dst.position.satellites = 0;
        if (dst.id == own && (localPosition.latitude_i || localPosition.longitude_i)) {
            dst.position.latitude = localPosition.latitude_i;
            dst.position.longitude = localPosition.longitude_i;
            dst.position.satellites = localPosition.sats_in_view;
            dst.position.timestamp = localPosition.timestamp;
        }
        if ((dst.id == own &&
             (config.position.fixed_position || config.position.gps_mode != meshtastic_Config_PositionConfig_GpsMode_ENABLED)) ||
            elapsed(dst.motion.received) > Motion::peerLifetime)
            dst.motion = {};
        meshtastic_DeviceMetrics metrics{};
        if (uiconfig.has_node_highlight && uiconfig.node_highlight.iaq_switch) {
            meshtastic_EnvironmentMetrics env{};
            dst.hasAir = nodeDB->copyNodeEnvironment(dst.id, env) && env.has_iaq;
        }
        dst.favorite = nodeInfoLiteIsFavorite(node);
        dst.hasDeviceMetrics = nodeDB->copyNodeTelemetry(dst.id, metrics) && metrics.has_battery_level;
        dst.deviceMetrics.battery_level = metrics.battery_level;
        if (reordered || located != dst.position.hasCoordinates())
            ++nodeVersion;
    }

    void syncNodes(bool sweep)
    {
        const auto own = nodeDB->getNodeNum();
        if (!sweep) {
            for (unsigned i = 0; i < pending.count; ++i) {
                const auto id = pending.ids[i];
                if (id == own)
                    continue;
                const auto *node = nodeDB->getMeshNode(id);
                if (node && !nodeInfoLiteIsIgnored(node))
                    syncNode(node, own);
                else if (peers.erase(id))
                    ++nodeVersion;
            }
            if (const auto *self = nodeDB->getMeshNode(own))
                syncNode(self, own);
            pending.clear();
            return;
        }
        pending.clear();
        lastSweep = ticks();
        for (auto &[id, n] : peers)
            n.stale = true;
        uint32_t index = 0;
        while (const auto *node = nodeDB->readNextMeshNode(index)) {
            if (!nodeInfoLiteIsIgnored(node))
                syncNode(node, own);
        }
        for (auto it = peers.begin(); it != peers.end();) {
            if (it->second.stale) {
                it = peers.erase(it);
                ++nodeVersion;
            } else
                ++it;
        }
    }

    void syncChats(bool recheck = false)
    {
        const auto revision = messageStore.revision();
        const auto own = nodeDB->getNodeNum();
        uint8_t enabled = 0;
        for (unsigned i = 0; i < 8; ++i)
            if (channelName(i))
                enabled |= 1U << i;
        const bool same = revision == chatRevision && own == chatOwner && enabled == chatChannels;
        if (same && !recheck)
            return;
        chatOwner = own;
        chatChannels = enabled;
        chatRevision = revision;
        cachedChat = UINT32_MAX;
        for (const auto &chat : recent) {
            auto it = peers.find(chat.id);
            if (it != peers.end())
                it->second.hasChat = false;
        }
        recent.clear();
        messageStore.visitM9Chats(this, [](void *ctx, const M9ChatSummary &entry) {
            auto &m = *static_cast<Native *>(ctx);
            if (entry.id >= 8 || m.channelName(entry.id)) {
                m.recent.push_back(entry);
                auto it = m.peers.find(entry.id);
                if (it != m.peers.end())
                    it->second.hasChat = true;
            }
        });
    }

    bool transmit(uint32_t id, const uint8_t *bytes, size_t size, uint32_t request = 0)
    {
        lastSendError = "Send failed";
        if (!config.lora.tx_enabled || redacted() || !size || size > meshtastic_Constants_DATA_PAYLOAD_LEN)
            return false;
        const bool direct = id >= 8;
        const auto *node = direct ? nodeDB->getMeshNode(id) : nullptr;
        if (direct ? !node || nodeInfoLiteIsIgnored(node) || nodeInfoLiteIsUnmessagable(node) : !channelName(id))
            return false;
        const bool pki = node && node->public_key.size == 32 && !owner.is_licensed && config.security.private_key.size == 32;
        if (request && (!pki || status().locked))
            return false;
        auto *p = router->allocForSending();
        if (!p)
            return false;
        p->to = direct ? id : NODENUM_BROADCAST;
        p->channel = pki ? 0 : direct ? node->channel : id;
        p->want_ack = true;
        p->pki_encrypted = pki;
        if (request) {
            p->id = request;
            const auto &key = meshwork::pairedKey();
            p->public_key.size = key.size();
            memcpy(p->public_key.bytes, key.data(), key.size());
        }
        p->decoded.portnum = request ? meshtastic_PortNum_PRIVATE_APP : meshtastic_PortNum_TEXT_MESSAGE_APP;
        p->decoded.dest = p->to;
        p->decoded.payload.size = size;
        memcpy(p->decoded.payload.bytes, bytes, size);
        // sendToMesh takes ownership, so retain the plaintext for local history first.
        auto copy = *p;
        const auto result = service->sendToMesh(p, RX_SRC_LOCAL, true);
        if (result != ERRNO_OK) {
            if (result == meshtastic_Routing_Error_TOO_LARGE)
                lastSendError = "Message too long";
            else if (result == meshtastic_Routing_Error_DUTY_CYCLE_LIMIT)
                lastSendError = "Duty cycle limit";
            else if (result == meshtastic_Routing_Error_NO_CHANNEL)
                lastSendError = "Channel unavailable";
            else if (result == meshtastic_Routing_Error_PKI_SEND_FAIL_PUBLIC_KEY)
                lastSendError = "Recipient key unavailable";
            else if (result == ERRNO_NO_INTERFACES)
                lastSendError = "Radio unavailable";
            return false;
        }
        if (!request) {
            copy.from = 0;
            messageStore.tryAddFromPacket(copy);
            syncChats();
        }
        return true;
    }

    Key readKey()
    {
        if (!m9Version)
            return {};
        const uint8_t address = m9Version == 1 ? TSTC8_KB_V1_ADDR : TSTC8_KB_V2_ADDR;
        Wire.beginTransmission(address);
        Wire.write(1);
        if (Wire.endTransmission(false) || Wire.requestFrom(address, uint8_t(1)) != 1)
            return {};
        return decodeKey(Wire.read());
    }

    int32_t runOnce() override
    {
        inviteSession.tick();
        if (Throttle::hasElapsed(invitePinSweep, 5000)) {
            invitePinSweep = ticks();
            reconcileInvitePins();
        }
        Key key = readKey();
        if (key.code) {
            powerFSM.trigger(EVENT_INPUT);
            lastKey = ticks();
            if (!lit) {
                key = {};
                dirty = true;
            }
        }
        const bool sleeping =
            !pairing() && uiconfig.screen_timeout && elapsed(lastKey) >= unsigned(uiconfig.screen_timeout) * 1000;
        digitalWrite(KB_LED, !sleeping && (uiconfig.keyboard_backlight == 1 ||
                                           (uiconfig.keyboard_backlight == 2 && elapsed(lastKey) < 3000)));
        if (sleeping)
            active.stop();
        if (wifiScan.running() && (sleeping || !writable()))
            stopWifiScan();
        if (lastRadio.valid && !tools::freshSignal(true, lastRadio.at, ticks()))
            lastRadio.valid = false;
        if (sleeping && lit) {
            map.release();
            lcd.brightness(0);
            lit = false;
            gate.sleep();
            banner.clear();
            meshtastic_security::lockScreen();
        }
        if (transfer) {
            if (sleeping || key.code == HOME_KEY || key.code == Escape || key.code == Left || key.code == Enter || redacted() ||
                screenLocked() || status().locked || pairing() || config.security.is_managed)
                stopMapTransfer();
            else {
                const auto before = transfer->status();
                transfer->poll(ticks());
                const auto after = transfer->status();
                if (before.bytes != after.bytes)
                    lastKey = ticks();
                if (before.phase != after.phase)
                    dirty = true;
            }
        }
        if (historyJob) {
            if (sleeping || key.code == HOME_KEY || key.code == Escape || key.code == Left || redacted() || screenLocked() ||
                status().locked || pairing() || config.security.is_managed)
                cancelImport();
            else
                pollHistory();
        }
        if (!sleeping) {
            // Coalesce bursts of radio traffic without delaying key events.
            const bool refresh = !lit || (dirty && elapsed(lastSync) >= 250);
            if (refresh || elapsed(lastSync) >= 1000) {
                const bool sweep = !lit || pending.full || elapsed(lastSweep) >= 5000;
                syncNodes(sweep);
                syncChats(sweep);
                lastSync = ticks();
                dirty = false;
            }
            const auto start = micros();
            if (const auto *pixels = update(*this, key, refresh)) {
                const auto rendered = micros();
                auto &peak = current == Panel::Map ? peakMap : peakRender;
                peak = std::max(peak, uint32_t(rendered - start));
                lcd.flush(*pixels);
                peakFlush = std::max(peakFlush, uint32_t(micros() - rendered));
                lcd.brightness(uiconfig.screen_brightness ? uiconfig.screen_brightness : 153);
                lit = true;
            }
        }
        if (const auto *out = meshwork::take())
            if (!transmit(out->destination, out->bytes, out->size, out->packetId))
                meshwork::delivery(nodeDB->getNodeNum(), out->packetId, true);
        return sleeping ? 60 : 20;
    }

  public:
    Native() : OSThread("M9 Slint")
    {
        loadInvitePins();
        pinMode(KB_LED, OUTPUT);
        lcd.begin();
        messageStore.loadFromFlash();
        meshtastic_CannedMessageModuleConfig presets{};
        const auto loaded = nodeDB->loadProto("/prefs/cannedConf.proto", meshtastic_CannedMessageModuleConfig_size,
                                              sizeof(presets), &meshtastic_CannedMessageModuleConfig_msg, &presets);
        std::string text = presets.messages;
        if (loaded != LoadFileResult::LOAD_SUCCESS)
            text = "OK|On my way|Thank you|Please repeat";
        for (size_t i = 0; i < text.size();) {
            const size_t end = text.find('|', i);
            if (end != i)
                replies.push_back(text.substr(i, end - i));
            if (end == text.npos)
                break;
            i = end + 1;
        }
        lastKey = ticks();
    }

    Status status() const override
    {
        const bool known = powerStatus && powerStatus->isInitialized();
        const bool external = known && powerStatus->getHasUSB();
        const unsigned level = known && powerStatus->getHasBattery() ? powerStatus->getBatteryChargePercent() : 101;
        if (level <= 100)
            snprintf(battery, sizeof(battery), "%u%%", level);
        else
            strlcpy(battery, external ? "USB" : "--", sizeof(battery));
        return {myRegion ? myRegion->name : "--",
                DisplayFormatters::getModemPresetDisplayName(config.lora.modem_preset, false, config.lora.use_preset),
                DisplayFormatters::getDeviceRole(config.device.role),
                battery,
                owner.long_name,
                nodeDB->getNodeNum(),
                uint32_t(getValidTime(RTCQualityFromNet)),
                unread.total(),
                int(tools::brightnessPercent(uiconfig.screen_brightness)),
                uiconfig.screen_timeout,
                map.view.zoom(),
                config.position.gps_mode == meshtastic_Config_PositionConfig_GpsMode_ENABLED,
                soundOn(),
                config.lora.tx_enabled,
                gate.settingsLocked(uiconfig.settings_lock, ticks()),
                true,
                external && level <= 100,
                !config.position.fixed_position && gpsStatus && gpsStatus->getHasLock()};
    }

    bool pairing() const override
    {
        return bluetoothStatus && bluetoothStatus->getConnectionState() == meshtastic::BluetoothStatus::ConnectionState::PAIRING;
    }
    std::string pairingCode() const override
    {
        if (!pairing())
            return {};
        const auto code = bluetoothStatus->getPasskey();
        return std::string(code.size() < 6 ? 6 - code.size() : 0, '0') + code;
    }
    bool redacted() const override { return meshtastic_security::shouldRedactDisplay(); }
    bool unlock(const std::string &pin) override { return gate.verify(pin, uiconfig.pin_code, ticks(), false); }
    bool screenLocked() const override { return gate.screenLocked(uiconfig.screen_lock); }
    bool unlockScreen(const std::string &pin) override { return gate.verify(pin, uiconfig.pin_code, ticks(), true); }
    bool pinPaused() const override { return gate.paused(ticks()); }
    unsigned protection() const override
    {
        return (uiconfig.screen_lock ? 1u : 0u) | (uiconfig.settings_lock ? 2u : 0u) | (uiconfig.pin_code ? 4u : 0u);
    }
    bool protect(unsigned flags, const std::string &pin) override
    {
        if (!writable() || (flags & ~3u) || (!pin.empty() && !AccessGate::validPin(pin)) ||
            (flags && pin.empty() && !uiconfig.pin_code))
            return false;
        const auto previous = protection();
        const auto oldCode = uiconfig.pin_code;
        uiconfig.screen_lock = (flags & 1) != 0;
        uiconfig.settings_lock = (flags & 2) != 0;
        if (!pin.empty())
            uiconfig.pin_code = strtoul(pin.c_str(), nullptr, 10);
        if (!saveSettings()) {
            uiconfig.screen_lock = previous & 1;
            uiconfig.settings_lock = previous & 2;
            uiconfig.pin_code = oldCode;
            return false;
        }
        gate.authorized(ticks());
        return true;
    }

    Panel panel() const override { return current; }
    uint32_t nodeRevision() const override { return nodeVersion; }
    const NodeStore::Records &nodes() const override { return peers; }
    const char *channelName(uint32_t id) const override
    {
        return id < channels.getNumChannels() && channels.getByIndex(id).role != meshtastic_Channel_Role_DISABLED
                   ? channels.getName(id)
                   : nullptr;
    }
    ChannelKey channelKey(uint32_t id) const override
    {
        return classifyChannel(channelFile.channels, channelFile.channels_count, id);
    }
    uint32_t chatId() const override { return recipient; }
    uint32_t chatUnread(uint32_t id) const override { return unread.count(id); }
    void chatVisibility(uint32_t id, bool visible) override { latestVisible = id == recipient && visible; }
    void chatSeen(uint32_t id, const ChatHistory &history) override
    {
        if (!unread.count(id))
            return;
        const auto packet = unread.lastPacket(id);
        const auto sender = unread.lastSender(id);
        for (const auto &entry : history.messages)
            if (entry.packetId == packet && entry.node == sender && !entry.sent) {
                unread.clear(id);
                return;
            }
    }
    unsigned chatCount() const override { return recent.size(); }
    uint32_t chatAt(unsigned i) const override { return i < recent.size() ? recent[i].id : UINT32_MAX; }
    std::string_view preview(uint32_t id) const override
    {
        for (const auto &chat : recent)
            if (chat.id == id)
                return chat.snippet;
        return {};
    }
    const ChatHistory *history(uint32_t id) const override
    {
        if (cachedChat == id && cachedChatRevision == messageStore.revision())
            return &selectedChat;
        selectedChat.messages.clear();
        messageStore.visitM9History(id, &selectedChat, [](void *ctx, const M9HistoryEntry &msg) {
            auto status = msg.status == AckStatus::ACKED     ? LogMessage::eAcked
                          : msg.status == AckStatus::NACKED  ? LogMessage::eFailed
                          : msg.status == AckStatus::TIMEOUT ? LogMessage::eNoResponse
                          : msg.status == AckStatus::RELAYED ? LogMessage::eHeard
                                                             : LogMessage::eNone;
            static_cast<ChatHistory *>(ctx)->messages.push_back({std::string(msg.text, msg.textLength),
                                                                 msg.sender == nodeDB->getNodeNum(), msg.sender, status,
                                                                 msg.isBootRelative ? 0u : msg.timestamp, msg.packetId});
        });
        cachedChat = id;
        cachedChatRevision = messageStore.revision();
        return &selectedChat;
    }
    const char *reply(unsigned i) const override { return i < replies.size() ? replies[i].c_str() : nullptr; }
    bool saveReply(unsigned index, const std::string &text) override
    {
        if (!writable() || index > replies.size() || text.find('|') != std::string::npos)
            return false;
        auto next = replies;
        if (index == next.size()) {
            if (text.empty())
                return false;
            next.push_back(text);
        } else if (text.empty())
            next.erase(next.begin() + index);
        else
            next[index] = text;
        meshtastic_CannedMessageModuleConfig presets{};
        std::string joined;
        for (const auto &entry : next) {
            if (!joined.empty())
                joined += '|';
            joined += entry;
        }
        if (joined.size() >= sizeof(presets.messages))
            return false;
        memcpy(presets.messages, joined.c_str(), joined.size() + 1);
        if (!nodeDB->saveProto("/prefs/cannedConf.proto", meshtastic_CannedMessageModuleConfig_size,
                               &meshtastic_CannedMessageModuleConfig_msg, &presets))
            return false;
        replies = std::move(next);
        return true;
    }
    size_t messageLimit(uint32_t id) const override
    {
        const bool direct = id >= 8;
        const auto *node = direct ? nodeDB->getMeshNode(id) : nullptr;
        if (direct ? !node : !channelName(id))
            return 0;
        const bool key = node && node->public_key.size == 32;
        const bool pki = key && !owner.is_licensed && config.security.private_key.size == 32;
        meshtastic_MeshPacket packet{};
        packet.to = direct ? id : NODENUM_BROADCAST;
        packet.channel = pki ? 0 : direct ? node->channel : id;
        packet.pki_encrypted = pki;
        packet.decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
        packet.decoded.dest = packet.to;
        packet.decoded.has_bitfield = true;
        packet.decoded.bitfield = config.lora.config_ok_to_mqtt;
        size_t overhead = 0;
#if !MESHTASTIC_EXCLUDE_PKI
        if (wouldEncryptWithPKC(&packet, packet.channel, key))
            overhead = MESHTASTIC_PKC_OVERHEAD;
        else
#endif
            if (channels.isAEADEnabled(packet.channel))
            overhead = MESHTASTIC_AEAD_OVERHEAD;
        packet.decoded.payload.size = meshtastic_Constants_DATA_PAYLOAD_LEN;
        size_t encoded = 0;
        if (!pb_get_encoded_size(&encoded, &meshtastic_Data_msg, &packet.decoded))
            return 0;
        return textCapacity(packet.decoded.payload.size, encoded, MAX_LORA_PAYLOAD_LEN - MESHTASTIC_HEADER_LENGTH - overhead);
    }
    const char *sendError() const override { return lastSendError; }
    bool send(uint32_t id, const std::string &text) override
    {
        return transmit(id, reinterpret_cast<const uint8_t *>(text.data()), text.size());
    }
    const char *mapTitle() const override { return map.title(); }
    geo::View &mapView() override { return map.view; }
    bool drawMap(MapPixels &pixels, bool reset, carto::Roads *roads) override { return map.draw(pixels, reset, roads); }
    tools::ActiveTools *activeTools() override { return &active; }
    bool startMapTransfer() override
    {
        if (transfer || !lit || pairing() || redacted() || screenLocked() || status().locked || config.security.is_managed ||
            rebootAtMsec || shutdownAtMsec)
            return false;
        map.release();
        transfer.reset(new (std::nothrow) MapTransferNative());
        if (!transfer || !transfer->start(ticks())) {
            stopMapTransfer();
            return false;
        }
        return true;
    }
    void stopMapTransfer() override
    {
        if (transfer)
            transfer->stop();
        transfer.reset();
    }
    MapTransferStatus mapTransferStatus() const override { return transfer ? transfer->status() : MapTransferStatus{}; }
#include "slint/DeviceNative.inc"
#include "slint/ImportNative.inc"
#include "slint/InviteNative.inc"
#include "slint/MqttNative.inc"
#include "slint/PacketNative.inc"
#include "slint/PreferencesNative.inc"
#include "slint/RadioNative.inc"
#include "slint/RadioProfileNative.inc"
#include "slint/ShareNative.inc"
#include "slint/StandaloneNative.inc"
#include "slint/WaypointNative.inc"
#include "slint/WifiNative.inc"
    bool clearToolStats() override
    {
        if (screenLocked() || status().locked || redacted())
            return false;
        packets.clearStatistics();
        peakRender = peakMap = peakFlush = lcd.peakHoldUs = 0;
        lcd.pixelBytes = map.redraws = map.cacheHits = map.cacheRequests = 0;
        return true;
    }
    bool clearPacketLog() override
    {
        if (screenLocked() || status().locked || redacted())
            return false;
        packets.clearLog();
        return true;
    }
    bool canProbe() const
    {
        return lit && !redacted() && !screenLocked() && !status().locked && config.lora.tx_enabled &&
               !config.security.is_managed && !pairing();
    }
    bool detectorPing() override
    {
        return canProbe() && nodeInfoModule && nodeInfoModule->sendOurNodeInfo(NODENUM_BROADCAST, true, 0, true);
    }
    unsigned routeHops() const override { return traceRouteModule ? traceRouteModule->routeHops() : 0; }
    uint32_t routeHop(unsigned i) const override { return traceRouteModule ? traceRouteModule->routeHop(i) : 0; }
    bool routeReturning(unsigned i) const override { return traceRouteModule && traceRouteModule->routeReturning(i); }
    uint32_t requestPosition(uint32_t id, uint8_t ch) override
    {
        if (!canProbe() || !id || id == NODENUM_BROADCAST || id == nodeDB->getNodeNum() || !channelName(ch) || !peers.count(id) ||
            peers.at(id).channel != ch || peers.at(id).hopsAway != 0)
            return false;
        auto *packet = router->allocForSending();
        if (!packet)
            return false;
        packet->to = id;
        packet->channel = ch;
        packet->hop_limit = 0;
        packet->want_ack = false;
        packet->decoded.portnum = meshtastic_PortNum_POSITION_APP;
        packet->decoded.want_response = true;
        packet->decoded.payload.size = 0;
        if (!packet->id)
            packet->id = generatePacketId();
        if (!packet->id) {
            packetPool.release(packet);
            return 0;
        }
        const uint32_t requestId = packet->id;
        return service->sendToMesh(packet, RX_SRC_LOCAL, true) == ERRNO_OK ? requestId : 0;
    }
    uint32_t requestNode(uint32_t id, RequestKind kind) override
    {
        const auto it = peers.find(id);
        if (!canProbe() || !router || !service || id == nodeDB->getNodeNum() || it == peers.end() ||
            !channelName(it->second.channel))
            return 0;
        auto *packet = router->allocForSending();
        if (!packet)
            return 0;
        packet->to = id;
        packet->channel = it->second.channel;
        packet->want_ack = false;
        packet->decoded.want_response = true;
        packet->decoded.portnum =
            kind == RequestKind::Position ? meshtastic_PortNum_POSITION_APP : meshtastic_PortNum_TELEMETRY_APP;
        packet->decoded.payload.size = 0;
        if (kind == RequestKind::Sensors) {
            meshtastic_Telemetry request = meshtastic_Telemetry_init_zero;
            request.which_variant = meshtastic_Telemetry_environment_metrics_tag;
            packet->decoded.payload.size = pb_encode_to_bytes(
                packet->decoded.payload.bytes, sizeof(packet->decoded.payload.bytes), &meshtastic_Telemetry_msg, &request);
            if (!packet->decoded.payload.size) {
                packetPool.release(packet);
                return 0;
            }
        }
        if (!packet->id)
            packet->id = generatePacketId();
        if (!packet->id) {
            packetPool.release(packet);
            return 0;
        }
        const auto requestId = packet->id;
        return service->sendToMesh(packet, RX_SRC_LOCAL, true) == ERRNO_OK ? requestId : 0;
    }
    bool ping() { return service->trySendPosition(NODENUM_BROADCAST) != MeshService::PingResult::NotSent; }
    bool toggleGps()
    {
        if (!gps)
            return false;
        gps->toggleGpsMode();
        return true;
    }
    bool startRoute(uint32_t id) { return traceRouteModule && traceRouteModule->startTraceRoute(id); }
    bool saveSettings()
    {
        return nodeDB->saveProto(uiconfigFileName, meshtastic_DeviceUIConfig_size, &meshtastic_DeviceUIConfig_msg, &uiconfig);
    }
    bool selectRole(unsigned id)
    {
        constexpr meshtastic_Config_DeviceConfig_Role roles[] = {
            meshtastic_Config_DeviceConfig_Role_CLIENT,        meshtastic_Config_DeviceConfig_Role_CLIENT_MUTE,
            meshtastic_Config_DeviceConfig_Role_TRACKER,       meshtastic_Config_DeviceConfig_Role_LOST_AND_FOUND,
            meshtastic_Config_DeviceConfig_Role_SENSOR,        meshtastic_Config_DeviceConfig_Role_TAK,
            meshtastic_Config_DeviceConfig_Role_CLIENT_HIDDEN, meshtastic_Config_DeviceConfig_Role_TAK_TRACKER};
        if (id >= std::size(roles))
            return false;
        if (config.device.role != roles[id]) {
            config.device.role = roles[id];
            service->reloadConfig(SEGMENT_CONFIG);
            rebootAtMsec = Time::timerEndsAtMillis(DEFAULT_REBOOT_SECONDS * 1000);
        }
        return true;
    }
    bool act(Action action, uint32_t id) override;
    const tools::PacketLog *packetLog() const override { return &packets; }
    tools::Stats toolStats() const override
    {
        return tools::Stats{packets.count(),
                            unsigned(peers.size()),
                            peakRender,
                            peakMap,
                            peakFlush,
                            lcd.peakHoldUs,
                            unsigned(lcd.pixelBytes / 1024),
                            map.redraws,
                            map.cacheHits,
                            map.cacheRequests,
                            unsigned(uxTaskGetStackHighWaterMark(nullptr)),
                            unsigned(ESP.getMinFreeHeap()),
                            unsigned(ESP.getFreePsram() / 1024)};
    }
    std::string info(Action action) const override;
    void position(uint32_t id, const meshtastic_Position &p)
    {
        if (redacted() || nodeInfoLiteIsIgnored(nodeDB->getMeshNode(id)))
            return;
        pending.note(id);
        const bool self = id == nodeDB->getNodeNum();
        if (p.latitude_i || p.longitude_i)
            peers[id].position.timestamp = p.timestamp;
        if (self && config.position.fixed_position)
            peers[id].motion = {};
        else if (self || p.latitude_i || p.longitude_i)
            peers[id].motion.observe(p, ticks(), self);
        dirty = true;
    }
    void receive(const meshtastic_MeshPacket &packet);
};
Native *native = nullptr;

bool Native::act(Action action, uint32_t id)
{
    if ((redacted() || screenLocked() || rebootAtMsec || shutdownAtMsec) && action != Action::Home)
        return false;
    switch (action) {
    case Action::Alert:
        return toggleSound();
    case Action::Home:
        map.release();
        current = Panel::Home;
        latestVisible = false;
        return true;
    case Action::Chat:
        if (id < 8 ? !channelName(id) : !peers.count(id) || peers.at(id).unmessagable)
            return false;
        current = Panel::Chat;
        recipient = id;
        latestVisible = false;
        if (banner.chat == id)
            banner.clear();
        return true;
    case Action::Map:
        if (!map.focus(peers, id ? id : nodeDB->getNodeNum()))
            return false;
        current = Panel::Map;
        return true;
    default:
        break;
    }
    return tools::activate(action, id, status(), uiconfig, *this);
}

std::string Native::info(Action action) const
{
    const auto s = status();
    if (action == Action::Packets)
        return packets.text();
    if (action == Action::Route)
        return traceRouteModule ? traceRouteModule->displayText() : "Route unavailable";
    if (action == Action::Scanner || action == Action::Detector)
        return tools::signals(action, s.own, peers, ticks());
    return tools::deviceInfo(s, peers.size(), packets.count(), ESP.getFreeHeap() / 1024, ESP.getFreePsram() / 1024);
}

void Native::receive(const meshtastic_MeshPacket &p)
{
    if (isM9PrivateInvite(p)) {
        inviteReceive(p);
        return;
    }
    if (p.which_payload_variant != meshtastic_MeshPacket_decoded_tag || redacted() ||
        nodeInfoLiteIsIgnored(nodeDB->getMeshNode(p.from)))
        return;
    pending.note(p.from);
    active.observe(p.from, p.to, p.decoded.portnum, nodeDB->getNodeNum(), ticks());
    const bool radio = p.transport_mechanism == meshtastic_MeshPacket_TransportMechanism_TRANSPORT_LORA;
    if (radio && p.from && p.from != nodeDB->getNodeNum() && p.has_rx_rssi)
        lastRadio = {ticks(), p.rx_rssi, p.rx_snr, true};
    const bool direct = tools::directSignal(radio && !p.via_mqtt, p.has_rx_rssi, getHopsAway(p));
    if (direct && p.from && p.from != nodeDB->getNodeNum()) {
        auto &peer = peers[p.from];
        peer.rssi = p.rx_rssi;
        peer.snr = p.rx_snr;
        peer.signalAt = ticks();
        peer.signalValid = true;
        ++peer.signalSequence;
    }
    packets.append(p.from, p.decoded.portnum, p.rx_rssi, p.has_rx_rssi, p.to, p.channel, getValidTime(RTCQualityFromNet),
                   p.rx_snr, p.id, packetExtra(p));
    if (direct && p.decoded.request_id && active.pendingCount() != 0 && p.decoded.portnum == meshtastic_PortNum_POSITION_APP) {
        meshtastic_Position position{};
        if (pb_decode_from_bytes(p.decoded.payload.bytes, p.decoded.payload.size, &meshtastic_Position_msg, &position))
            active.observeScan(p.from, p.to, p.decoded.request_id, nodeDB->getNodeNum(), p.rx_rssi, p.rx_snr, direct, ticks());
    }
    const auto &data = p.decoded;
    nodeRequest.state(ticks());
    if (data.request_id && data.portnum == meshtastic_PortNum_POSITION_APP) {
        meshtastic_Position fix{};
        const bool valid = pb_decode_from_bytes(data.payload.bytes, data.payload.size, &meshtastic_Position_msg, &fix) &&
                           (fix.latitude_i || fix.longitude_i);
        nodeRequest.observe(p.from, p.to, nodeDB->getNodeNum(), data.request_id, RequestKind::Position, valid);
    } else if (data.request_id && data.portnum == meshtastic_PortNum_TELEMETRY_APP) {
        meshtastic_Telemetry value{};
        const bool valid =
            pb_decode_from_bytes(data.payload.bytes, data.payload.size, &meshtastic_Telemetry_msg, &value) &&
            value.which_variant == meshtastic_Telemetry_environment_metrics_tag &&
            (value.variant.environment_metrics.has_temperature || value.variant.environment_metrics.has_relative_humidity ||
             value.variant.environment_metrics.has_barometric_pressure || value.variant.environment_metrics.has_iaq ||
             value.variant.environment_metrics.has_voltage || value.variant.environment_metrics.has_current);
        nodeRequest.observe(p.from, p.to, nodeDB->getNodeNum(), data.request_id, RequestKind::Sensors, valid);
    }
    if (data.portnum == meshtastic_PortNum_PRIVATE_APP && data.payload.size >= 3 && data.payload.bytes[0] == 'M' &&
        data.payload.bytes[1] == 'W' && data.payload.bytes[2] == 3 && p.to == nodeDB->getNodeNum()) {
        meshwork::receive(p.from, p.to, p.pki_encrypted, p.public_key.bytes, p.public_key.size, data.payload.bytes,
                          data.payload.size);
    } else if (data.portnum == meshtastic_PortNum_ROUTING_APP && data.request_id) {
        meshtastic_Routing routing{};
        if (pb_decode_from_bytes(data.payload.bytes, data.payload.size, &meshtastic_Routing_msg, &routing) &&
            routing.which_variant == meshtastic_Routing_error_reason_tag) {
            const bool failed = routing.error_reason != meshtastic_Routing_Error_NONE;
            if (!failed || routing.error_reason == meshtastic_Routing_Error_NO_RESPONSE)
                active.observeScan(p.from, p.to, data.request_id, nodeDB->getNodeNum(), p.rx_rssi, p.rx_snr, direct, ticks());
            meshwork::delivery(p.from, data.request_id, failed);
            messageStore.applyM9Ack(data.request_id, p.from, failed);
        }
    } else if ((data.portnum == meshtastic_PortNum_TEXT_MESSAGE_APP || data.portnum == meshtastic_PortNum_ALERT_APP ||
                data.portnum == meshtastic_PortNum_DETECTION_SENSOR_APP) &&
               p.from != nodeDB->getNodeNum()) {
        if (!p.from || (p.to != NODENUM_BROADCAST && p.to != nodeDB->getNodeNum()))
            return;
        const uint32_t chat = p.to == NODENUM_BROADCAST ? p.channel : p.from;
        unread.receive(chat, p.id, p.from);
        const bool silent =
            (isMutedForPacket(p) || nodeInfoLiteIsMuted(nodeDB->getMeshNode(p.from))) && !MeshService::isAlertPayload(p);
        if (!silent && (soundOn() || uiconfig.banner_enabled))
            lastKey = ticks();
        if (!screenLocked() && !pairing() &&
            (data.portnum != meshtastic_PortNum_TEXT_MESSAGE_APP || current != Panel::Chat || recipient != chat ||
             !latestVisible)) {
            const auto kind = data.portnum == meshtastic_PortNum_ALERT_APP              ? Banner::Kind::Alert
                              : data.portnum == meshtastic_PortNum_DETECTION_SENSOR_APP ? Banner::Kind::Detection
                                                                                        : Banner::Kind::Chat;
            banner.receive(chat, ticks(), uiconfig.banner_enabled, silent, p.from, kind,
                           std::string_view(reinterpret_cast<const char *>(data.payload.bytes), data.payload.size));
        }
    }
    dirty = true;
}
} // namespace
} // namespace flipctl

void lateInitVariant()
{
    static flipctl::Native display;
    flipctl::native = &display;
}

void m9Position(uint32_t id, const meshtastic_Position &position)
{
    if (flipctl::native)
        flipctl::native->position(id, position);
}

void m9Receive(const meshtastic_MeshPacket &p)
{
    if (flipctl::native)
        flipctl::native->receive(p);
}
#if !MESHTASTIC_EXCLUDE_WAYPOINT
void m9WaypointReceived(const meshtastic_MeshPacket &packet, const StoredWaypoint &stored)
{
    if (flipctl::native)
        flipctl::native->waypointReceived(packet, stored);
}
#endif
#endif
