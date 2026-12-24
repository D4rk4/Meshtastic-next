#pragma once
#include "MeshWork.h"

namespace flipctl::meshwork
{
enum Op : uint8_t {
    Spaces = 1,
    Tasks,
    Read,
    Create,
    Reply,
    Stop,
    History,
    Approval,
    Allow,
    Deny,
    Approvals,
    Activity,
    Report,
    Overview,
    Turns,
    Turn,
    ReadPlus
};

namespace wire
{
#ifndef M9_MW31
#define M9_MW31 0
#endif
#ifndef M9_MW32
#define M9_MW32 0
#endif
constexpr bool EXTENDED = M9_MW31;
constexpr bool DRE = M9_MW32 && EXTENDED;
constexpr uint8_t DRE_HINT = 0x80;
constexpr uint8_t VERSION = 3, CONTROL = 0x90, ERROR_REPLY = 255;
constexpr size_t PREFIX = 12, HEADER = 18, BLOCK = 160, MAX_PACKET = 187;
constexpr bool isObject(uint8_t op)
{
    return op == Create || op == Reply || op == History || op == Activity || op == Report || (EXTENDED && op == Turn);
}
constexpr bool isList(uint8_t op)
{
    return op == Spaces || op == Tasks || op == Approvals || (EXTENDED && op == Turns);
}
struct Hint {
    uint8_t tag[16]{};
    uint16_t bytes = 0;
    uint8_t frames = 0;
};
struct Versions {
    Hint history, report;
};
bool validText(const uint8_t *p, size_t size);
bool validPrefix(const uint8_t *data, size_t size);
bool encodeControl(const Frame &request, Frame &packet);
bool decodeBusy(const Frame &request, const uint8_t *packet, size_t size, uint16_t &seconds);
struct Control {
    Versions versions;
    std::array<uint8_t, 8> turnToken{};
    uint32_t id = 0;
    uint8_t state = 0, page = 0;
    bool more = false;
    const uint8_t *data = nullptr;
    size_t size = 0;
};
bool decodeControl(const Frame &request, const uint8_t *packet, size_t size, Control &out);
} // namespace wire
} // namespace flipctl::meshwork
