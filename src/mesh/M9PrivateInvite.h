#pragma once

#include "meshtastic/mesh.pb.h"
#include "security/SecureZero.h"

inline bool isM9PrivateInvite(const meshtastic_MeshPacket &packet)
{
    if (packet.which_payload_variant != meshtastic_MeshPacket_decoded_tag ||
        packet.decoded.portnum != meshtastic_PortNum_PRIVATE_APP || packet.decoded.payload.size < 3)
        return false;
    const auto *p = packet.decoded.payload.bytes;
    return p[0] == 'M' && p[1] == '9' && p[2] == 'I';
}

struct M9InvitePacketWiper {
    meshtastic_MeshPacket &packet;
    ~M9InvitePacketWiper()
    {
        if (isM9PrivateInvite(packet))
            meshtastic_security::secure_zero(&packet.decoded, sizeof(packet.decoded));
    }
};
