#ifdef M9_SLINT
#include "FlipCtl.h"
#include "mesh/Channels.h"

namespace flipctl
{
ChannelKey classifyChannel(const meshtastic_Channel *list, size_t count, uint32_t id)
{
    if (id >= count || list[id].role == meshtastic_Channel_Role_DISABLED)
        return ChannelKey::Unknown;
    const auto *channel = &list[id];
    if (!channel->settings.psk.size && channel->role == meshtastic_Channel_Role_SECONDARY) {
        size_t primary = 0;
        while (primary < count && list[primary].role != meshtastic_Channel_Role_PRIMARY)
            ++primary;
        if (primary >= count)
            return ChannelKey::Unknown;
        channel = &list[primary];
    }
    const auto &psk = channel->settings.psk;
    if (!psk.size || (psk.size == 1 && !psk.bytes[0]))
        return ChannelKey::None;
    // Match the indexed default family in Channels.cpp without exposing key material to the renderer.
    if (psk.size == 1 || (psk.size == sizeof(defaultpsk) && memcmp(psk.bytes, defaultpsk, sizeof(defaultpsk) - 1) == 0))
        return ChannelKey::Default;
    return ChannelKey::Custom;
}
} // namespace flipctl
#endif
