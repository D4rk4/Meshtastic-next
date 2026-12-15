#ifdef M9_SLINT
#include "MeshWorkProtocol.h"
#include <cstring>

namespace flipctl::meshwork::wire
{
bool validPrefix(const uint8_t *p, size_t size)
{
    if (!p || size < PREFIX || size > MAX_PACKET || p[0] != 'M' || p[1] != 'W' || p[2] != VERSION)
        return false;
    for (size_t i = 4; i < PREFIX; ++i)
        if (p[i])
            return true;
    return false;
}

static uint32_t objectId(const uint8_t *p)
{
    return p[0] | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

bool encodeControl(const Frame &request, Frame &packet)
{
    if (request.size != HEADER || !validPrefix(request.bytes, request.size))
        return false;
    const uint8_t op = request.bytes[3], page = request.bytes[16];
    if (!isList(op) && page)
        return false;
    packet = request;
    packet.size = PREFIX;
    switch (op) {
    case Overview:
        break;
    case Spaces:
    case Approvals:
        packet.bytes[packet.size++] = page;
        break;
    case Tasks:
        packet.size += 5;
        break;
    case Read:
    case Stop:
    case Approval:
    case Allow:
    case Deny:
        if (!objectId(request.bytes + PREFIX))
            return false;
        packet.size += 4;
        break;
    default:
        return false;
    }
    return true;
}

bool decodeControl(const Frame &request, const uint8_t *packet, size_t size, Control &out)
{
    const auto op = request.bytes[3];
    if (op < Spaces || op > Overview || isObject(op) || !validPrefix(packet, size) || packet[3] != (CONTROL | op) ||
        memcmp(request.bytes + 4, packet + 4, 8))
        return false;
    out = {};
    const uint8_t *p = packet + PREFIX;
    size -= PREFIX;
    if (op == Overview) {
        if (size != 4)
            return false;
    } else if (isList(op)) {
        if (size < 2 || p[0] != request.bytes[16] || p[1] > 1 || (p[0] == 255 && p[1]))
            return false;
        out.page = p[0];
        out.more = p[1];
        p += 2;
        size -= 2;
    } else {
        if (size < 5 || !(out.id = objectId(p)) || !p[4] || p[4] > 10)
            return false;
        if ((op == Read || op == Stop) && out.id != objectId(request.bytes + PREFIX))
            return false;
        if (op == Approval && (p[4] != 5 || size == 5))
            return false;
        out.state = p[4];
        p += 5;
        size -= 5;
    }
    out.data = p;
    out.size = size;
    return true;
}
} // namespace flipctl::meshwork::wire
#endif
