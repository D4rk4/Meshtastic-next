#pragma once
#include <climits>
#include <cstdint>
#include <string_view>

namespace flipctl
{
inline bool parseCoordinate(std::string_view text, unsigned limit, int32_t &out)
{
    if (text.empty())
        return false;
    bool negative = false;
    if (text.front() == '-' || text.front() == '+') {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    if (text.empty())
        return false;
    uint64_t whole = 0, fraction = 0, scale = 1000000;
    bool decimal = false, digit = false;
    unsigned fractionalDigits = 0;
    for (char c : text) {
        if (c == '.' && !decimal) {
            decimal = true;
            continue;
        }
        if (c < '0' || c > '9')
            return false;
        digit = true;
        if (!decimal) {
            whole = whole * 10 + unsigned(c - '0');
            if (whole > limit)
                return false;
        } else {
            if (++fractionalDigits > 7)
                return false;
            fraction += unsigned(c - '0') * scale;
            scale /= 10;
        }
    }
    const uint64_t scaled = whole * 10000000 + fraction;
    if (!digit || scaled > uint64_t(limit) * 10000000 || scaled > INT32_MAX)
        return false;
    out = negative ? -int32_t(scaled) : int32_t(scaled);
    return true;
}

inline bool parseAltitude(std::string_view text, int32_t &out)
{
    if (text.empty())
        return false;
    bool negative = false;
    if (text.front() == '-' || text.front() == '+') {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    if (text.empty())
        return false;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9')
            return false;
        value = value * 10 + unsigned(c - '0');
        if (value > uint64_t(INT32_MAX) + unsigned(negative))
            return false;
    }
    out = negative ? int32_t(-int64_t(value)) : int32_t(value);
    return true;
}

enum class RequestKind { Position, Sensors };
enum class RequestState { Idle, Waiting, Received, TimedOut };
struct NodeRequest {
    static constexpr uint32_t timeout = 45000;
    uint32_t peer = 0, id = 0, started = 0;
    RequestKind kind = RequestKind::Position;
    RequestState current = RequestState::Idle;

    bool start(uint32_t node, uint32_t packet, RequestKind type, uint32_t now)
    {
        if (!node || !packet)
            return false;
        peer = node;
        id = packet;
        kind = type;
        started = now;
        current = RequestState::Waiting;
        return true;
    }
    RequestState state(uint32_t now)
    {
        if (current == RequestState::Waiting && uint32_t(now - started) >= timeout)
            current = RequestState::TimedOut;
        return current;
    }
    bool observe(uint32_t from, uint32_t to, uint32_t own, uint32_t request, RequestKind type, bool valid)
    {
        if (current != RequestState::Waiting || !valid || from != peer || to != own || request != id || type != kind)
            return false;
        current = RequestState::Received;
        return true;
    }
};
} // namespace flipctl
