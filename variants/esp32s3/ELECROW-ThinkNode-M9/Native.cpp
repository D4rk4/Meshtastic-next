#ifdef M9_SLINT
#include "configuration.h"
#include "FlipCtl.h"
#include "MeshWork.h"
#include "DisplayFormatters.h"
#include "MessageStore.h"
#include "PowerStatus.h"
#include "BluetoothStatus.h"
#include "PowerFSM.h"
#include "main.h"
#include "UptimeClock.h"
#include "concurrency/OSThread.h"
#include "gps/GPS.h"
#include "gps/RTC.h"
#include "mesh/Channels.h"
#include "mesh/MeshRadio.h"
#include "mesh/MeshService.h"
#include "mesh/Router.h"
#include "mesh/mesh-pb-constants.h"
#include "meshtastic/cannedmessages.pb.h"
#include "modules/TraceRouteModule.h"
#include "security/LockdownDisplay.h"
#include "slint/Panel.h"
#include "slint/Atlas.h"
#include "slint/Tiles.h"
#include <Wire.h>

namespace flipctl
{
uint32_t ticks() { return millis(); }

namespace
{
class Native final : public Mesh, public concurrency::OSThread
{
    LCD lcd;
    TileMap map;
    NodeStore::Records peers;
    std::map<uint32_t, ChatHistory> chats;
    std::vector<uint32_t> recent;
    std::vector<std::string> replies;
    uint32_t recipient = 0, lastKey = 0, lastSync = 0, unread = 0;
    uint32_t lastPin = 0, unlockedAt = 0;
    unsigned attempts = 0;
    Panel current = Panel::Home;
    bool lit = false, dirty = true, authenticated = false;
    mutable char battery[12]{};
    char packets[6][48]{};
    unsigned received = 0;
    uint32_t chatRevision = 0, peakRender = 0, peakFlush = 0, peakMap = 0;

    void syncNodes()
    {
        const auto own = nodeDB->getNodeNum();
        // The numeric map key stays stable. Mark and sweep avoids a second
        // NodeDB lookup per peer when its underlying hot store is large.
        for (auto &[id, n] : peers)
            n.id = 0;
        uint32_t index = 0;
        while (const auto *node = nodeDB->readNextMeshNode(index)) {
            if (nodeInfoLiteIsIgnored(node))
                continue;
            auto &dst = peers[node->num];
            dst.id = node->num;
            dst.lastHeard = node->last_heard;
            dst.channel = node->channel;
            dst.snr = node->snr;
            dst.hopsAway = node->has_hops_away ? node->hops_away : -1;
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
            dst.position = {pos.latitude_i, pos.longitude_i, 0};
            if (dst.id == own && (localPosition.latitude_i || localPosition.longitude_i))
                dst.position = {localPosition.latitude_i, localPosition.longitude_i, localPosition.sats_in_view};
            if ((dst.id == own && (config.position.fixed_position ||
                                  config.position.gps_mode != meshtastic_Config_PositionConfig_GpsMode_ENABLED)) ||
                elapsed(dst.motion.received) > Motion::peerLifetime)
                dst.motion = {};
            meshtastic_DeviceMetrics metrics{};
            dst.hasDeviceMetrics = nodeDB->copyNodeTelemetry(dst.id, metrics) && metrics.has_battery_level;
            dst.deviceMetrics.battery_level = metrics.battery_level;
        }
        for (auto it = peers.begin(); it != peers.end();) {
            if (!it->second.id)
                it = peers.erase(it);
            else
                ++it;
        }
    }

    void syncChats()
    {
        uint32_t revision = nodeDB->getNodeNum();
        auto mix = [&](uint32_t v) { revision = (revision ^ v) * 16777619u; };
        for (const auto &m : messageStore.getLiveMessages()) {
            if (!messageStore.isMessageVisible(m) || (m.type == MessageType::BROADCAST && !channelName(m.channelIndex)))
                continue;
            mix(m.packetId);
            mix(m.sender);
            mix(m.dest);
            mix(m.channelIndex);
            mix(m.timestamp);
            mix(m.textOffset);
            mix(m.textLength);
            mix(unsigned(m.ackStatus));
        }
        if (revision == chatRevision)
            return;
        chatRevision = revision;
        recent.clear();
        chats.clear();
        for (const auto &msg : messageStore.getLiveMessages()) {
            if (!messageStore.isMessageVisible(msg))
                continue;
            const bool sent = msg.sender == nodeDB->getNodeNum();
            const uint32_t id = msg.type == MessageType::BROADCAST ? msg.channelIndex : sent ? msg.dest : msg.sender;
            if (id < 8 && !channelName(id))
                continue;
            auto status = msg.ackStatus == AckStatus::ACKED ? LogMessage::eAcked
                          : msg.ackStatus == AckStatus::NACKED ? LogMessage::eFailed
                          : msg.ackStatus == AckStatus::TIMEOUT ? LogMessage::eNoResponse
                          : msg.ackStatus == AckStatus::RELAYED ? LogMessage::eHeard : LogMessage::eNone;
            chats[id].messages.push_back({MessageStore::getText(msg), sent, msg.sender, status});
            recent.erase(std::remove(recent.begin(), recent.end(), id), recent.end());
            recent.insert(recent.begin(), id);
        }
    }

    bool transmit(uint32_t id, const uint8_t *bytes, size_t size, uint32_t request = 0)
    {
        if (!config.lora.tx_enabled || redacted() || !size || size > meshtastic_Constants_DATA_PAYLOAD_LEN)
            return false;
        const bool direct = id >= 8;
        const auto *node = direct ? nodeDB->getMeshNode(id) : nullptr;
        if (direct ? !node || nodeInfoLiteIsIgnored(node) || nodeInfoLiteIsUnmessagable(node) : !channelName(id))
            return false;
        const bool pki = node && node->public_key.size == 32;
        if (request && (!pki || status().locked))
            return false;
        auto *p = router->allocForSending();
        if (!p)
            return false;
        p->to = direct ? id : NODENUM_BROADCAST;
        p->channel = pki ? 0 : direct ? node->channel : id;
        p->want_ack = true;
        p->pki_encrypted = pki;
        if (request)
            p->id = request;
        p->decoded.portnum = request ? meshtastic_PortNum_PRIVATE_APP : meshtastic_PortNum_TEXT_MESSAGE_APP;
        p->decoded.dest = p->to;
        p->decoded.payload.size = size;
        memcpy(p->decoded.payload.bytes, bytes, size);
        // sendToMesh takes ownership, so retain the plaintext for local history first.
        auto copy = *p;
        if (service->sendToMesh(p, RX_SRC_LOCAL, true) != ERRNO_OK)
            return false;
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
        Key key = readKey();
        if (key.code) {
            powerFSM.trigger(EVENT_INPUT);
            lastKey = ticks();
            if (!lit) {
                key = {};
                dirty = true;
            }
        }
        const bool sleeping = !pairing() && uiconfig.screen_timeout && elapsed(lastKey) >= unsigned(uiconfig.screen_timeout) * 1000;
        digitalWrite(KB_LED, !sleeping && (uiconfig.keyboard_backlight == 1 ||
                                         (uiconfig.keyboard_backlight == 2 && elapsed(lastKey) < 3000)));
        if (sleeping && lit) {
            lcd.brightness(0);
            lit = authenticated = false;
            meshtastic_security::lockScreen();
        }
        if (!sleeping) {
            // Coalesce bursts of radio traffic without delaying key events.
            const bool refresh = !lit || (dirty && elapsed(lastSync) >= 250);
            if (refresh || elapsed(lastSync) >= 1000) {
                syncNodes();
                syncChats();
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
        pinMode(KB_LED, OUTPUT);
        lcd.begin();
        messageStore.loadFromFlash();
        meshtastic_CannedMessageModuleConfig presets{};
        nodeDB->loadProto("/prefs/cannedConf.proto", meshtastic_CannedMessageModuleConfig_size, sizeof(presets),
                          &meshtastic_CannedMessageModuleConfig_msg, &presets);
        std::string text = presets.messages;
        if (text.empty())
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
        const unsigned level = powerStatus ? powerStatus->getBatteryChargePercent() : 101;
        snprintf(battery, sizeof(battery), level <= 100 ? "%u%%" : "USB", level);
        return {myRegion ? myRegion->name : "--",
                DisplayFormatters::getModemPresetDisplayName(config.lora.modem_preset, false, config.lora.use_preset),
                DisplayFormatters::getDeviceRole(config.device.role), battery, owner.long_name, nodeDB->getNodeNum(),
                uint32_t(getValidTime(RTCQualityFromNet)), unread, int((uiconfig.screen_brightness * 100 + 127) / 255),
                uiconfig.screen_timeout, map.view.zoom(), config.position.gps_mode == meshtastic_Config_PositionConfig_GpsMode_ENABLED,
                uiconfig.alert_enabled, config.lora.tx_enabled,
                uiconfig.settings_lock && (!authenticated || elapsed(unlockedAt) > 120000), true,
                powerStatus && powerStatus->getIsCharging()};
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
    bool unlock(const std::string &pin) override
    {
        if (attempts >= 3 && elapsed(lastPin) < 30000)
            return false;
        lastPin = ticks();
        if (pin.empty() || !uiconfig.pin_code || strtoul(pin.c_str(), nullptr, 10) != uiconfig.pin_code) {
            ++attempts;
            return false;
        }
        attempts = 0;
        authenticated = true;
        unlockedAt = ticks();
        return true;
    }

    Panel panel() const override { return current; }
    const NodeStore::Records &nodes() const override { return peers; }
    const char *channelName(uint32_t id) const override
    {
        return id < channels.getNumChannels() && channels.getByIndex(id).role != meshtastic_Channel_Role_DISABLED
                   ? channels.getName(id) : nullptr;
    }
    ChannelKey channelKey(uint32_t id) const override { return classifyChannel(channelFile.channels, channelFile.channels_count, id); }
    uint32_t chatId() const override { return recipient; }
    unsigned chatCount() const override { return recent.size(); }
    uint32_t chatAt(unsigned i) const override { return i < recent.size() ? recent[i] : UINT32_MAX; }
    const ChatHistory *history(uint32_t id) const override
    {
        auto it = chats.find(id);
        return it == chats.end() ? nullptr : &it->second;
    }
    const char *reply(unsigned i) const override { return i < replies.size() ? replies[i].c_str() : nullptr; }
    bool send(uint32_t id, const std::string &text) override
    {
        return transmit(id, reinterpret_cast<const uint8_t *>(text.data()), text.size());
    }
    const char *mapTitle() const override { return map.title(); }
    const geo::View *mapView() const override { return &map.view; }
    bool tiles(MapPixels &pixels, bool reset, carto::Roads *roads) override { return map.draw(pixels, reset, roads); }
    bool act(Action action, uint32_t id) override;
    std::string info(Action action) const override;
    void position(uint32_t id, const meshtastic_Position &p)
    {
        if (redacted() || nodeInfoLiteIsIgnored(nodeDB->getMeshNode(id)))
            return;
        const bool self = id == nodeDB->getNodeNum();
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
    if (redacted())
        return false;
    switch (action) {
    case Action::Home:
        current = Panel::Home;
        return true;
    case Action::Chat:
        if (id < 8 ? !channelName(id) : !peers.count(id) || peers.at(id).unmessagable)
            return false;
        current = Panel::Chat;
        recipient = id;
        unread = 0;
        return true;
    case Action::Map:
        if (!map.focus(peers, id ? id : nodeDB->getNodeNum()))
            return false;
        current = Panel::Map;
        return true;
    case Action::PanUp: map.pan(0, -32); return true;
    case Action::PanDown: map.pan(0, 32); return true;
    case Action::PanLeft: map.pan(-32, 0); return true;
    case Action::PanRight: map.pan(32, 0); return true;
    case Action::ZoomIn: map.zoom(1); return true;
    case Action::ZoomOut: map.zoom(-1); return true;
    case Action::Center: return map.focus(peers, nodeDB->getNodeNum());
    case Action::MapOptions: map.nextStyle(); return true;
    default: break;
    }
    if (status().locked)
        return false;
    switch (action) {
    case Action::Ping:
        return config.lora.tx_enabled && service->trySendPosition(NODENUM_BROADCAST) != MeshService::PingResult::NotSent;
    case Action::GPS:
        if (!gps)
            return false;
        gps->toggleGpsMode();
        return true;
    case Action::Brightness:
        uiconfig.screen_brightness = uiconfig.screen_brightness >= 255 ? 51 : std::min(255, uiconfig.screen_brightness + 51);
        break;
    case Action::Timeout:
        uiconfig.screen_timeout = uiconfig.screen_timeout == 0 ? 15 : uiconfig.screen_timeout < 30 ? 30 :
                                  uiconfig.screen_timeout < 60 ? 60 : uiconfig.screen_timeout < 120 ? 120 : 0;
        break;
    case Action::Alert:
        uiconfig.alert_enabled = !uiconfig.alert_enabled;
        break;
    case Action::Role: {
        constexpr meshtastic_Config_DeviceConfig_Role roles[] = {
            meshtastic_Config_DeviceConfig_Role_CLIENT, meshtastic_Config_DeviceConfig_Role_CLIENT_MUTE,
            meshtastic_Config_DeviceConfig_Role_TRACKER, meshtastic_Config_DeviceConfig_Role_LOST_AND_FOUND};
        if (id >= std::size(roles))
            return false;
        if (config.device.role != roles[id]) {
            config.device.role = roles[id];
            service->reloadConfig(SEGMENT_CONFIG);
            rebootAtMsec = Time::timerEndsAtMillis(DEFAULT_REBOOT_SECONDS * 1000);
        }
        return true;
    }
    case Action::Route:
        return id && config.lora.tx_enabled && traceRouteModule && traceRouteModule->startTraceRoute(id);
    default: return true;
    }
    return nodeDB->saveProto(uiconfigFileName, meshtastic_DeviceUIConfig_size, &meshtastic_DeviceUIConfig_msg, &uiconfig);
}

std::string Native::info(Action action) const
{
    const auto s = status();
    if (action == Action::Statistics) {
        char stats[300];
        snprintf(stats, sizeof(stats), "Packets: %u   Nodes: %u\nPeak UI: %u us\nPeak map: %u us\nPeak SPI: %u us\n"
                 "Stack low: %u B\nHeap low: %u B\nPSRAM free: %u KiB",
                 received, unsigned(peers.size()), unsigned(peakRender), unsigned(peakMap), unsigned(peakFlush),
                 unsigned(uxTaskGetStackHighWaterMark(nullptr)), unsigned(ESP.getMinFreeHeap()), unsigned(ESP.getFreePsram() / 1024));
        return stats;
    }
    if (action == Action::Packets) {
        std::string log = "Received packets\n";
        for (unsigned i = 0; i < std::min(received, 6U); ++i)
            log += std::string(packets[(received - i - 1) % 6]) + "\n";
        return log;
    }
    if (action == Action::Route)
        return traceRouteModule ? traceRouteModule->displayText() : "Route unavailable";
    if (action == Action::Scanner || action == Action::Detector) {
        std::string result = action == Action::Scanner ? "Recent signal levels\n" : "Direct peers\n";
        for (const auto &[id, n] : peers) {
            if (result.size() >= 230)
                break;
            if (id != s.own && (action == Action::Scanner ? n.rssi != 0 : n.hopsAway == 0))
                result += std::string(n.user.short_name) + "   " + std::to_string(n.rssi) + " dBm\n";
        }
        return result;
    }
    return std::string(s.name) + "\n" + s.role + " / " + s.region + " / " + s.preset + "\nNodes: " +
           std::to_string(peers.size()) + "\nPackets: " + std::to_string(received) + "\nFree heap: " +
           std::to_string(ESP.getFreeHeap() / 1024) + " KiB\nFree PSRAM: " + std::to_string(ESP.getFreePsram() / 1024) + " KiB";
}

void Native::receive(const meshtastic_MeshPacket &p)
{
    if (p.which_payload_variant != meshtastic_MeshPacket_decoded_tag || redacted() ||
        nodeInfoLiteIsIgnored(nodeDB->getMeshNode(p.from)))
        return;
    if (p.has_rx_rssi)
        peers[p.from].rssi = p.rx_rssi;
    auto &line = packets[received++ % 6];
    snprintf(line, sizeof(line), "!%08x   port %u   %d dBm", unsigned(p.from), unsigned(p.decoded.portnum), int(p.rx_rssi));
    const auto &data = p.decoded;
    if (data.portnum == meshtastic_PortNum_PRIVATE_APP && data.payload.size >= 3 && data.payload.bytes[0] == 'M' &&
        data.payload.bytes[1] == 'W' && data.payload.bytes[2] == 3 && p.to == nodeDB->getNodeNum()) {
        meshwork::receive(p.from, p.to, p.pki_encrypted, data.payload.bytes, data.payload.size);
    } else if (data.portnum == meshtastic_PortNum_ROUTING_APP && data.request_id) {
        meshtastic_Routing routing{};
        if (pb_decode_from_bytes(data.payload.bytes, data.payload.size, &meshtastic_Routing_msg, &routing) &&
            routing.which_variant == meshtastic_Routing_error_reason_tag) {
            const bool failed = routing.error_reason != meshtastic_Routing_Error_NONE;
            meshwork::delivery(p.from, data.request_id, failed);
            messageStore.applyM9Ack(data.request_id, p.from, failed);
        }
    } else if (data.portnum == meshtastic_PortNum_TEXT_MESSAGE_APP && p.from != nodeDB->getNodeNum()) {
        if (current != Panel::Chat || recipient != (p.to == NODENUM_BROADCAST ? p.channel : p.from))
            ++unread;
        if (uiconfig.alert_enabled && !nodeInfoLiteIsMuted(nodeDB->getMeshNode(p.from)))
            lastKey = ticks();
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
#endif
