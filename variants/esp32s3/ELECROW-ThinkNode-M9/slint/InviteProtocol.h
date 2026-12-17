#pragma once

#include "Invite.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace flipctl::invite
{
using Key = std::array<uint8_t, 32>;
using Nonce = std::array<uint8_t, 16>;

struct Radio {
    uint32_t region = 0, preset = 0, bandwidth = 0, spread = 0, coding = 0, slot = 0, offset = 0, frequency = 0;
    bool usePreset = false;
};
struct Offer {
    char name[12]{};
    Key psk{};
    uint8_t pskSize = 0;
    uint32_t id = 0, channelNum = 0;
    bool aead = false;
    Radio radio{};
};

inline void wipe(void *data, size_t length)
{
    volatile uint8_t *p = static_cast<volatile uint8_t *>(data);
    while (length--)
        *p++ = 0;
}
inline bool sameRadio(const Radio &a, const Radio &b)
{
    return a.region == b.region && a.preset == b.preset && a.bandwidth == b.bandwidth && a.spread == b.spread &&
           a.coding == b.coding && a.slot == b.slot && a.offset == b.offset && a.frequency == b.frequency &&
           a.usePreset == b.usePreset;
}
inline bool sameOffer(const Offer &a, const Offer &b)
{
    return !std::memcmp(a.name, b.name, sizeof(a.name)) && a.psk == b.psk && a.pskSize == b.pskSize && a.id == b.id &&
           a.channelNum == b.channelNum && a.aead == b.aead && sameRadio(a.radio, b.radio);
}
inline bool validOffer(const Offer &offer)
{
    const auto *end = static_cast<const char *>(std::memchr(offer.name, '\0', sizeof(offer.name)));
    if (!offer.name[0] || !end || (offer.pskSize != 16 && offer.pskSize != 32))
        return false;
    return std::all_of(end, offer.name + sizeof(offer.name), [](char c) { return c == 0; }) &&
           std::any_of(offer.psk.begin(), offer.psk.begin() + offer.pskSize, [](uint8_t v) { return v != 0; }) &&
           std::all_of(offer.psk.begin() + offer.pskSize, offer.psk.end(), [](uint8_t v) { return v == 0; });
}

struct Host {
    virtual ~Host() = default;
    virtual uint32_t now() const = 0;
    virtual uint32_t self() const = 0;
    virtual bool random(uint8_t *, size_t) = 0;
    virtual bool verified(uint32_t peer, Key &key) const = 0;
    virtual uint64_t revision(const Offer &) const = 0;
    virtual Error prepare(unsigned slot, Offer &out) const = 0;
    virtual Error inspect(const Offer &, unsigned &slot) const = 0;
    virtual Error persist(const Offer &, unsigned slot) = 0;
    virtual bool send(uint32_t peer, const Key &, const uint8_t *, size_t) = 0;
};

class Session
{
    enum class Stage : uint8_t { Idle, SenderChallenge, SenderResult, ReceiverOffer, ReceiverDecision };
    enum class Kind : uint8_t { Hello = 1, Challenge, Offer, Result, Reject };
    static constexpr uint32_t lifetime = 120000;
    static constexpr size_t prefixSize = 37, offerSize = 87, maxSize = prefixSize + offerSize;
    Host &host;
    Stage stage = Stage::Idle;
    View current{};
    uint64_t nextGeneration = 0;
    uint32_t started = 0;
    Key peerKey{};
    Nonce nonce{}, challenge{};
    Offer offered{};

    static void put32(uint8_t *p, uint32_t n)
    {
        for (unsigned i = 0; i < 4; ++i)
            p[i] = uint8_t(n >> (8 * i));
    }
    static uint32_t get32(const uint8_t *p)
    {
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }
    static bool nonzero(const Nonce &v)
    {
        return std::any_of(v.begin(), v.end(), [](uint8_t b) { return b != 0; });
    }
    uint64_t newGeneration()
    {
        if (++nextGeneration == 0)
            ++nextGeneration;
        return nextGeneration;
    }
    static void encodeOffer(uint8_t *p, const Offer &o)
    {
        std::memcpy(p, o.name, 12);
        p += 12;
        *p++ = o.pskSize;
        std::memcpy(p, o.psk.data(), 32);
        p += 32;
        put32(p, o.id);
        p += 4;
        put32(p, o.channelNum);
        p += 4;
        *p++ = o.aead;
        *p++ = o.radio.usePreset;
        for (uint32_t v : {o.radio.region, o.radio.preset, o.radio.bandwidth, o.radio.spread, o.radio.coding, o.radio.slot,
                           o.radio.offset, o.radio.frequency}) {
            put32(p, v);
            p += 4;
        }
    }
    static bool decodeOffer(const uint8_t *p, Offer &o)
    {
        std::memcpy(o.name, p, 12);
        p += 12;
        o.pskSize = *p++;
        std::memcpy(o.psk.data(), p, 32);
        p += 32;
        o.id = get32(p);
        p += 4;
        o.channelNum = get32(p);
        p += 4;
        if (p[0] > 1 || p[1] > 1)
            return false;
        o.aead = *p++ != 0;
        o.radio.usePreset = *p++ != 0;
        uint32_t *fields[] = {&o.radio.region, &o.radio.preset, &o.radio.bandwidth, &o.radio.spread,
                              &o.radio.coding, &o.radio.slot,   &o.radio.offset,    &o.radio.frequency};
        for (auto *field : fields) {
            *field = get32(p);
            p += 4;
        }
        return validOffer(o);
    }
    bool transmit(Kind kind, Error error = Error::None)
    {
        uint8_t bytes[maxSize]{};
        bytes[0] = 'M';
        bytes[1] = '9';
        bytes[2] = 'I';
        bytes[3] = 1;
        bytes[4] = uint8_t(kind);
        std::memcpy(bytes + 5, nonce.data(), nonce.size());
        std::memcpy(bytes + 21, challenge.data(), challenge.size());
        size_t length = prefixSize;
        if (kind == Kind::Offer) {
            encodeOffer(bytes + prefixSize, offered);
            length += offerSize;
        }
        if (kind == Kind::Result)
            bytes[length++] = uint8_t(error);
        const bool ok = host.send(current.peer, peerKey, bytes, length);
        wipe(bytes, sizeof(bytes));
        return ok;
    }
    void finish(State state, Error error = Error::None)
    {
        stage = Stage::Idle;
        current.state = state;
        current.error = error;
        wipe(&offered, sizeof(offered));
        wipe(peerKey.data(), peerKey.size());
        wipe(nonce.data(), nonce.size());
        wipe(challenge.data(), challenge.size());
    }
    bool samePeer(uint32_t from, const Key &key) const { return current.peer == from && peerKey == key; }
    void receiveHello(uint32_t from, const Key &key, const Nonce &incoming)
    {
        if (stage != Stage::Idle)
            return;
        current = {};
        current.generation = newGeneration();
        current.state = State::Waiting;
        current.peer = from;
        current.incoming = true;
        peerKey = key;
        nonce = incoming;
        if (!host.random(challenge.data(), challenge.size()) || !nonzero(challenge)) {
            finish(State::Error, Error::Unavailable);
            return;
        }
        started = host.now();
        stage = Stage::ReceiverOffer;
        if (!transmit(Kind::Challenge))
            finish(State::Error, Error::Transport);
    }
    void receiveChallenge()
    {
        Offer fresh{};
        const Error error = host.prepare(current.slot, fresh);
        const bool matches = error == Error::None && sameOffer(offered, fresh);
        wipe(&fresh, sizeof(fresh));
        if (!matches) {
            finish(State::Error, error == Error::None ? Error::InvalidChannel : error);
            return;
        }
        stage = Stage::SenderResult;
        if (!transmit(Kind::Offer))
            finish(State::Error, Error::Transport);
    }
    void receiveOffer(const uint8_t *bytes)
    {
        Offer fresh{};
        if (!decodeOffer(bytes, fresh)) {
            wipe(&fresh, sizeof(fresh));
            return;
        }
        unsigned slot = 255;
        const Error error = host.inspect(fresh, slot);
        if (error != Error::None) {
            wipe(&fresh, sizeof(fresh));
            transmit(Kind::Result, error);
            finish(State::Error, error);
            return;
        }
        offered = fresh;
        wipe(&fresh, sizeof(fresh));
        current.state = State::Incoming;
        current.slot = slot;
        std::memcpy(current.channel, offered.name, sizeof(current.channel));
        stage = Stage::ReceiverDecision;
    }

  public:
    explicit Session(Host &h) : host(h) {}
    ~Session()
    {
        wipe(&offered, sizeof(offered));
        wipe(peerKey.data(), peerKey.size());
    }
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;
    View view() const { return current; }
    void forget(uint32_t peer)
    {
        if (stage != Stage::Idle && current.peer == peer)
            finish(State::Error, Error::ChangedKey);
    }
    void tick()
    {
        if (stage != Stage::Idle && uint32_t(host.now() - started) >= lifetime)
            finish(State::Timeout);
    }
    bool start(unsigned slot, uint32_t peer, uint64_t revision)
    {
        tick();
        if (stage != Stage::Idle)
            return false;
        current = {};
        current.generation = newGeneration();
        current.peer = peer;
        current.slot = slot;
        if (!peer || peer == host.self() || !host.verified(peer, peerKey)) {
            finish(State::Error, Error::Unverified);
            return false;
        }
        const Error error = host.prepare(slot, offered);
        if (error != Error::None || !validOffer(offered)) {
            finish(State::Error, error == Error::None ? Error::InvalidChannel : error);
            return false;
        }
        if (!revision || host.revision(offered) != revision) {
            finish(State::Error, Error::ChangedChannel);
            return false;
        }
        if (!host.random(nonce.data(), nonce.size()) || !nonzero(nonce)) {
            finish(State::Error, Error::Unavailable);
            return false;
        }
        current.state = State::Waiting;
        std::memcpy(current.channel, offered.name, sizeof(current.channel));
        started = host.now();
        stage = Stage::SenderChallenge;
        if (!transmit(Kind::Hello)) {
            finish(State::Error, Error::Transport);
            return false;
        }
        return true;
    }
    void receive(uint32_t from, uint32_t to, bool pki, const Key &key, const uint8_t *bytes, size_t size)
    {
        tick();
        if (!pki || to != host.self() || !from || from == host.self() || !bytes || size < prefixSize || bytes[0] != 'M' ||
            bytes[1] != '9' || bytes[2] != 'I' || bytes[3] != 1)
            return;
        Key trusted{};
        if (!host.verified(from, trusted) || trusted != key)
            return;
        Nonce inNonce{}, inChallenge{};
        std::memcpy(inNonce.data(), bytes + 5, 16);
        std::memcpy(inChallenge.data(), bytes + 21, 16);
        const Kind kind = Kind(bytes[4]);
        if (kind == Kind::Hello && size == prefixSize && nonzero(inNonce) && !nonzero(inChallenge)) {
            receiveHello(from, key, inNonce);
            return;
        }
        if (!samePeer(from, key) || inNonce != nonce)
            return;
        if (kind == Kind::Challenge && stage == Stage::SenderChallenge && size == prefixSize && nonzero(inChallenge)) {
            challenge = inChallenge;
            receiveChallenge();
            return;
        }
        if (inChallenge != challenge || !nonzero(challenge))
            return;
        if (kind == Kind::Offer && stage == Stage::ReceiverOffer && size == prefixSize + offerSize) {
            receiveOffer(bytes + prefixSize);
            return;
        }
        if (kind == Kind::Result && stage == Stage::SenderResult && size == prefixSize + 1 &&
            bytes[prefixSize] <= uint8_t(Error::ChangedChannel)) {
            const Error result = Error(bytes[prefixSize]);
            finish(result == Error::None ? State::Imported : State::Error, result);
            return;
        }
        if (kind == Kind::Reject && stage == Stage::SenderResult && size == prefixSize)
            finish(State::Rejected);
    }
    bool respond(bool accept, uint64_t generation)
    {
        tick();
        if (stage != Stage::ReceiverDecision || !generation || generation != current.generation)
            return false;
        Key key{};
        if (!host.verified(current.peer, key) || key != peerKey) {
            finish(State::Error, Error::ChangedKey);
            return false;
        }
        if (!accept) {
            const bool sent = transmit(Kind::Reject);
            finish(sent ? State::Rejected : State::Error, sent ? Error::None : Error::Transport);
            return sent;
        }
        unsigned slot = 255;
        Error result = host.inspect(offered, slot);
        if (result == Error::None && slot != current.slot)
            result = Error::NoSlot;
        if (result == Error::None)
            result = host.persist(offered, slot);
        const bool sent = transmit(Kind::Result, result);
        finish(result == Error::None ? State::Imported : State::Error, result);
        return result == Error::None && sent;
    }
};
} // namespace flipctl::invite
