#ifdef M9_SLINT
#include "MeshWork.h"
#include "mesh/NodeDB.h"
#include <cstring>

namespace flipctl::meshwork
{
GatewayKey peerKey(uint32_t node)
{
    GatewayKey result{};
    meshtastic_NodeInfoLite_public_key_t key{};
    if (nodeDB && nodeDB->copyPublicKeyAuthoritative(node, key) && key.size == result.size())
        memcpy(result.data(), key.bytes, key.size);
    return result;
}
} // namespace flipctl::meshwork
#endif
