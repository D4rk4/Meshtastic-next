#ifdef M9_SLINT
#include "MeshWorkProtocol.h"
#include <cstring>

namespace flipctl::meshwork::wire
{
bool validText(const uint8_t *p, size_t size)
{
    for (size_t i = 0; i < size;) {
        const uint8_t first = p[i++];
        if (first < 128) {
            if ((first < 32 && first != '\n') || first == 127)
                return false;
            continue;
        }
        if (first < 194 || first > 244)
            return false;
        int n = first < 224 ? 1 : first < 240 ? 2 : 3;
        if (i + n > size || (first == 224 && p[i] < 160) || (first == 237 && p[i] >= 160) || (first == 240 && p[i] < 144) ||
            (first == 244 && p[i] >= 144))
            return false;
        while (n--)
            if ((p[i++] & 192) != 128)
                return false;
    }
    return true;
}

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

bool decodeBusy(const Frame &request, const uint8_t *packet, size_t size, uint16_t &seconds)
{
    if (!EXTENDED || size != 14 || !validPrefix(request.bytes, request.size) || !validPrefix(packet, size) || packet[3] != 0xfe ||
        memcmp(request.bytes + 4, packet + 4, 8))
        return false;
    const uint16_t wait = uint16_t(packet[12]) | (uint16_t(packet[13]) << 8);
    if (!wait || wait > 3600)
        return false;
    seconds = wait;
    return true;
}

bool encodeControl(const Frame &request, Frame &packet)
{
    if (request.size != HEADER || !validPrefix(request.bytes, request.size))
        return false;
    const uint8_t op = request.bytes[3], page = request.bytes[16];
    if ((!isList(op) && page) || (op > Overview && !EXTENDED))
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
    case Turns:
        if (!objectId(request.bytes + PREFIX))
            return false;
        [[fallthrough]];
    case Tasks:
        packet.size += 5;
        break;
    case ReadPlus:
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

static bool readHint(const uint8_t *p, Hint &hint)
{
    memcpy(hint.tag, p, 16);
    hint.bytes = uint16_t(p[16]) | (uint16_t(p[17]) << 8);
    hint.frames = p[18];
    if (!hint.frames) {
        static constexpr uint8_t empty[18]{};
        return !memcmp(p, empty, sizeof(empty));
    }
    return hint.bytes <= 8192 && hint.frames <= (hint.bytes + 23 + 172) / 173;
}

bool decodeControl(const Frame &request, const uint8_t *packet, size_t size, Control &out)
{
    const auto op = request.bytes[3];
    if (op < Spaces || op > (EXTENDED ? ReadPlus : Overview) || isObject(op) || !validPrefix(packet, size) ||
        packet[3] != (CONTROL | op) || memcmp(request.bytes + 4, packet + 4, 8))
        return false;
    out = {};
    const uint8_t *p = packet + PREFIX;
    size -= PREFIX;
    if (op == Overview) {
        if (size != 4)
            return false;
    } else if (isList(op)) {
        const bool turns = op == Turns;
        if (size < 2 || p[0] != request.bytes[16] || (turns ? (p[1] != 0x80 && p[1] != 0x81) : p[1] > 1) ||
            (p[0] == 255 && (p[1] & 1)))
            return false;
        out.page = p[0];
        out.more = p[1] & 1;
        p += 2;
        size -= 2;
        if (turns) {
            static constexpr uint8_t zero[8]{};
            if (size < sizeof(zero) || !memcmp(p, zero, sizeof(zero)))
                return false;
            memcpy(out.turnToken.data(), p, out.turnToken.size());
            p += out.turnToken.size();
            size -= out.turnToken.size();
            const uint8_t *row = p;
            size_t remaining = size;
            unsigned count = 0;
            while (remaining) {
                if (remaining < 6 || !objectId(row) || row[4] > 10 || !row[5] || row[5] > 35 || row[5] > remaining - 6 ||
                    ++count > 4 || !validText(row + 6, row[5]))
                    return false;
                remaining -= 6 + row[5];
                row += 6 + row[5];
            }
        }
    } else {
        if (size < 5 || !(out.id = objectId(p)) || !p[4] || p[4] > 10)
            return false;
        if ((op == Read || op == ReadPlus || op == Stop) && out.id != objectId(request.bytes + PREFIX))
            return false;
        if (op == Approval && (p[4] != 5 || size == 5))
            return false;
        out.state = p[4];
        p += 5;
        size -= 5;
        if (op == ReadPlus) {
            if (size < 38 || !readHint(p, out.versions.history) || !readHint(p + 19, out.versions.report))
                return false;
            p += 38;
            size -= 38;
        }
    }
    out.data = p;
    out.size = size;
    return true;
}
} // namespace flipctl::meshwork::wire
#endif
