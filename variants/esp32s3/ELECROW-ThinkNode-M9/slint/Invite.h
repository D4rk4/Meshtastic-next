#pragma once

#include <cstdint>

namespace flipctl::invite
{
enum class State : uint8_t { Idle, Waiting, Incoming, Imported, Rejected, Timeout, Error };
enum class Error : uint8_t {
    None,
    Unavailable,
    Unverified,
    InvalidChannel,
    InheritedKey,
    NoSlot,
    Conflict,
    Duplicate,
    Incompatible,
    Transport,
    Storage,
    Busy,
    ChangedKey,
    ChangedChannel
};

struct View {
    State state = State::Idle;
    Error error = Error::None;
    uint32_t peer = 0;
    uint64_t generation = 0;
    unsigned slot = 255;
    bool incoming = false;
    char channel[12]{};
};
} // namespace flipctl::invite
