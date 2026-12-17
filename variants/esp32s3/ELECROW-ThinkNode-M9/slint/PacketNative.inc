static tools::PacketLog::Extra packetExtra(const meshtastic_MeshPacket &packet)
{
    tools::PacketLog::Extra extra;
    const auto &data = packet.decoded;
    if (data.portnum == meshtastic_PortNum_TELEMETRY_APP) {
        meshtastic_Telemetry telemetry = meshtastic_Telemetry_init_zero;
        if (pb_decode_from_bytes(data.payload.bytes, data.payload.size, &meshtastic_Telemetry_msg, &telemetry))
            extra.telemetry = uint8_t(telemetry.which_variant);
    } else if (data.portnum == meshtastic_PortNum_TRACEROUTE_APP) {
        meshtastic_RouteDiscovery route = meshtastic_RouteDiscovery_init_zero;
        if (pb_decode_from_bytes(data.payload.bytes, data.payload.size, &meshtastic_RouteDiscovery_msg, &route)) {
            extra.towardsCount = std::min<std::size_t>(route.route_count, extra.towards.size());
            extra.backCount = std::min<std::size_t>(route.route_back_count, extra.back.size());
            std::copy_n(route.route, extra.towardsCount, extra.towards.begin());
            std::copy_n(route.route_back, extra.backCount, extra.back.begin());
        }
    }
    return extra;
}
