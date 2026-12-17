unsigned waypointCount() const override
{
#if !MESHTASTIC_EXCLUDE_WAYPOINT
    unsigned count = 0;
    for (const auto &entry : waypointStore.getWaypoints())
        count += !WaypointStore::isExpired(entry);
    return count;
#else
    return 0;
#endif
}

#if !MESHTASTIC_EXCLUDE_WAYPOINT
static Waypoint waypointView(const StoredWaypoint &entry)
{
    const auto &p = entry.waypoint;
    return {p.id,
            p.expire,
            p.latitude_i,
            p.longitude_i,
            p.has_latitude_i && p.has_longitude_i,
            p.name,
            p.description,
            p.icon,
            entry.creatorNodeNum,
            p.locked_to,
            entry.m9Revision};
}
#endif

Waypoint waypointAt(unsigned wanted) const override
{
#if !MESHTASTIC_EXCLUDE_WAYPOINT
    for (const auto &entry : waypointStore.getWaypoints())
        if (!WaypointStore::isExpired(entry) && wanted-- == 0)
            return waypointView(entry);
#endif
    (void)wanted;
    return {};
}

Waypoint waypointById(uint32_t id) const override
{
#if !MESHTASTIC_EXCLUDE_WAYPOINT
    const auto *entry = waypointStore.findWaypoint(id);
    if (entry && !WaypointStore::isExpired(*entry))
        return waypointView(*entry);
#else
    (void)id;
#endif
    return {};
}

uint64_t waypointDestinationRevision(WaypointAction action, uint32_t target) const override
{
#if !MESHTASTIC_EXCLUDE_WAYPOINT
    if (!nodeDB || !service || !router || !config.lora.tx_enabled)
        return 0;
    uint64_t hash = 14695981039346656037ULL;
    auto add = [&hash](const void *bytes, size_t count) {
        const auto *p = static_cast<const uint8_t *>(bytes);
        while (count--)
            hash = (hash ^ *p++) * 1099511628211ULL;
    };
    add(&target, sizeof(target));
    const auto own = nodeDB->getNodeNum();
    add(&own, sizeof(own));
    const auto channelRevision = channels.channelRevision();
    add(&channelRevision, sizeof(channelRevision));
    if (action == WaypointAction::Channel) {
        if (!channelName(target))
            return 0;
        meshtastic_MeshPacket candidate = meshtastic_MeshPacket_init_zero;
        candidate.from = own;
        candidate.to = NODENUM_BROADCAST;
        candidate.channel = target;
        candidate.which_payload_variant = meshtastic_MeshPacket_decoded_tag;
        candidate.decoded.portnum = meshtastic_PortNum_WAYPOINT_APP;
        if (isBlockedEventCoordinatePacket(&candidate))
            return 0;
    } else if (action == WaypointAction::Direct) {
#if MESHTASTIC_EXCLUDE_PKI
        return 0;
#else
        const auto *peer = target >= 8 && target != NODENUM_BROADCAST && target != own ? nodeDB->getMeshNode(target) : nullptr;
        if (!peer || nodeInfoLiteIsIgnored(peer) || nodeInfoLiteIsUnmessagable(peer) || peer->public_key.size != 32 ||
            owner.is_licensed || config.security.private_key.size != 32)
            return 0;
        uint8_t anyKeyByte = 0;
        for (const auto byte : peer->public_key.bytes)
            anyKeyByte |= byte;
        if (!anyKeyByte)
            return 0;
        add(peer->public_key.bytes, peer->public_key.size);
        add(peer->short_name, strnlen(peer->short_name, sizeof(peer->short_name)));
        add(peer->long_name, strnlen(peer->long_name, sizeof(peer->long_name)));
        const auto generation = service->identityGeneration.load();
        add(&generation, sizeof(generation));
#endif
    } else {
        return 0;
    }
    return hash ? hash : 1;
#else
    (void)action;
    (void)target;
    return 0;
#endif
}

const char *waypointAction(WaypointAction action, const Waypoint &point, uint32_t target, uint32_t duration,
                           uint64_t expectedDestinationRevision) override
{
#if !MESHTASTIC_EXCLUDE_WAYPOINT
    if (action == WaypointAction::Save)
        lastWaypointId = 0;
    if (!writable() || !lit)
        return "Unavailable";
    const StoredWaypoint *original = point.id ? waypointStore.findWaypoint(point.id) : nullptr;
    if (point.id && (!original || WaypointStore::isExpired(*original) || !(waypointView(*original) == point)))
        return "Waypoint changed";
    if (action == WaypointAction::Delete) {
        if (!point.id)
            return "Waypoint unavailable";
        return waypointStore.removeLocalM9(point.id) ? nullptr : "Could not save waypoint";
    }
    if (action != WaypointAction::Save && action != WaypointAction::Channel && action != WaypointAction::Direct)
        return "Unavailable";
    if (action == WaypointAction::Save && (point.id || waypointCount() >= WAYPOINT_HISTORY_LIMIT))
        return point.id ? "Waypoint changed" : "Waypoint storage full";
    if (original && original->waypoint.expire > 1 && !getValidTime(RTCQuality::RTCQualityDevice))
        return "Time unavailable";
    if (action != WaypointAction::Save &&
        (!expectedDestinationRevision || waypointDestinationRevision(action, target) != expectedDestinationRevision))
        return action == WaypointAction::Direct ? "Recipient unavailable" : "Channel unavailable";

    meshtastic_Waypoint wp = meshtastic_Waypoint_init_zero;
    if (original)
        wp = original->waypoint;
    if (!original) {
        if (!point.located || point.lat < -900000000 || point.lat > 900000000 || point.lon < -1800000000 ||
            point.lon > 1800000000)
            return "Invalid coordinates";
        if (point.name.size() >= sizeof(wp.name) || point.description.size() >= sizeof(wp.description) ||
            point.name.find('\0') != std::string::npos || point.description.find('\0') != std::string::npos)
            return "Waypoint text too long";
        wp.has_latitude_i = wp.has_longitude_i = true;
        wp.latitude_i = point.lat;
        wp.longitude_i = point.lon;
        memcpy(wp.name, point.name.c_str(), point.name.size() + 1);
        memcpy(wp.description, point.description.c_str(), point.description.size() + 1);
        wp.icon = point.icon;
        wp.locked_to = point.lockedTo;
        if (duration) {
            const uint32_t now = getValidTime(RTCQuality::RTCQualityDevice);
            if (!now || duration > UINT32_MAX - now)
                return "Time unavailable";
            wp.expire = now + duration;
        }
    }
    if ((wp.icon >= 0xd800 && wp.icon <= 0xdfff) || wp.icon > 0x10ffff)
        return "Invalid icon";
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        wp.id = generatePacketId();
        if (wp.id && wp.id != point.id && !waypointStore.findWaypoint(wp.id))
            break;
        wp.id = 0;
    }
    if (!wp.id)
        return "Could not create waypoint";
    wp.local_only = action == WaypointAction::Save;
    if (action != WaypointAction::Save) {
        wp.has_inside_position_precision = false;
        wp.inside_position_precision = 0;
        WaypointStore::clearWireNotificationPreferences(wp);
    }
    meshtastic_MeshPacket packet = meshtastic_MeshPacket_init_zero;
    packet.from = nodeDB->getNodeNum();
    packet.which_payload_variant = meshtastic_MeshPacket_decoded_tag;
    packet.decoded.portnum = meshtastic_PortNum_WAYPOINT_APP;
    packet.decoded.payload.size =
        pb_encode_to_bytes(packet.decoded.payload.bytes, sizeof(packet.decoded.payload.bytes), &meshtastic_Waypoint_msg, &wp);
    if (!packet.decoded.payload.size)
        return "Invalid waypoint text";
    if (action == WaypointAction::Save) {
        if (!waypointStore.addLocalM9(packet))
            return "Could not save waypoint";
        lastWaypointId = wp.id;
        return nullptr;
    }
    auto *out = router->allocForSending();
    if (!out)
        return "Radio unavailable";
    if (action == WaypointAction::Direct) {
        const auto *peer = nodeDB->getMeshNode(target);
        if (!peer || peer->public_key.size != 32) {
            packetPool.release(out);
            return "Recipient unavailable";
        }
        out->public_key.size = 32;
        memcpy(out->public_key.bytes, peer->public_key.bytes, 32);
    }
    if (waypointDestinationRevision(action, target) != expectedDestinationRevision ||
        (point.id && !(waypointById(point.id) == point))) {
        packetPool.release(out);
        return "Waypoint or destination changed";
    }
    out->to = action == WaypointAction::Direct ? target : NODENUM_BROADCAST;
    out->channel = action == WaypointAction::Direct ? 0 : target;
    out->pki_encrypted = action == WaypointAction::Direct;
    out->want_ack = action == WaypointAction::Direct;
    out->decoded.portnum = meshtastic_PortNum_WAYPOINT_APP;
    out->decoded.dest = out->to;
    out->decoded.payload = packet.decoded.payload;
    if (isBlockedEventCoordinatePacket(out)) {
        packetPool.release(out);
        return "Channel unavailable";
    }
    const auto result = service->sendToMesh(out, RX_SRC_LOCAL, false);
    if (result == ERRNO_OK)
        return nullptr;
    if (result == meshtastic_Routing_Error_TOO_LARGE)
        return "Waypoint too long";
    if (result == meshtastic_Routing_Error_DUTY_CYCLE_LIMIT)
        return "Duty cycle limit";
    if (result == meshtastic_Routing_Error_NO_CHANNEL)
        return "Channel unavailable";
    if (result == meshtastic_Routing_Error_PKI_SEND_FAIL_PUBLIC_KEY || result == meshtastic_Routing_Error_PKI_FAILED)
        return "Recipient key unavailable";
    return "Send failed";
#else
    (void)action;
    (void)point;
    (void)target;
    (void)duration;
    (void)expectedDestinationRevision;
    return "Unavailable";
#endif
}

#if !MESHTASTIC_EXCLUDE_WAYPOINT
void waypointReceived(const meshtastic_MeshPacket &packet, const StoredWaypoint &stored)
{
    if (!nodeDB || !packet.from || packet.from == nodeDB->getNodeNum() ||
        (packet.to != NODENUM_BROADCAST && packet.to != nodeDB->getNodeNum()) || redacted() || screenLocked() ||
        status().locked || pairing() || nodeInfoLiteIsIgnored(nodeDB->getMeshNode(packet.from)) ||
        nodeInfoLiteIsMuted(nodeDB->getMeshNode(packet.from)) || isMutedForPacket(packet) || WaypointStore::isExpired(stored) ||
        (stored.waypoint.expire > 1 && !getValidTime(RTCQuality::RTCQualityDevice)))
        return;
    if (uiconfig.banner_enabled)
        waypointNotice = {stored.waypoint.id, packet.from, ticks()};
#if !MESHTASTIC_EXCLUDE_EXTERNALNOTIFICATION
    if (soundOn() && externalNotificationModule)
        externalNotificationModule->startNotification();
#endif
    if (uiconfig.banner_enabled || soundOn()) {
        lastKey = ticks();
        powerFSM.trigger(EVENT_RECEIVED_MSG);
    }
    dirty = true;
}
#endif
