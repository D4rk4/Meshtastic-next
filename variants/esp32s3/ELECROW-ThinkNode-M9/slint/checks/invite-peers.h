#pragma once
#include "../InviteProtocol.h"
#include <cassert>
#include <cstring>
#include <deque>
#include <random>
#include <vector>
namespace invite_test
{
using namespace flipctl::invite;
struct Frame {
    uint32_t from, to;
    Key key;
    std::vector<uint8_t> bytes;
};
struct Peer : Host {
    uint32_t id, clock = 0, counter = 0;
    Key own{}, remote{};
    uint32_t other;
    bool trusted = true, writable = true, failSend = false, failSave = false;
    bool installed = false;
    unsigned writes = 0;
    Offer source{};
    std::deque<Frame> *queue;
    Session session;
    Peer(uint32_t n, uint32_t o, std::deque<Frame> &q) : id(n), other(o), queue(&q), session(*this)
    {
        own.fill(uint8_t(n));
        remote.fill(uint8_t(o));
        std::strcpy(source.name, "Team");
        source.pskSize = 32;
        source.psk.fill(42);
        source.radio.region = 1;
        source.radio.preset = 2;
        source.radio.slot = 3;
    }
    uint32_t now() const override { return clock; }
    uint32_t self() const override { return id; }
    bool random(uint8_t *p, size_t n) override
    {
        for (size_t i = 0; i < n; ++i)
            p[i] = uint8_t(++counter + id);
        return true;
    }
    bool verified(uint32_t peer, Key &out) const override
    {
        out = remote;
        return trusted && peer == other;
    }
    uint64_t revision(const Offer &o) const override
    {
        uint64_t value = 1469598103934665603ULL;
        auto add = [&](uint32_t n) {
            for (unsigned i = 0; i < 4; ++i) {
                value ^= uint8_t(n >> (8 * i));
                value *= 1099511628211ULL;
            }
        };
        for (char c : o.name)
            add(uint8_t(c));
        for (uint8_t c : o.psk)
            add(c);
        for (uint32_t n :
             {uint32_t(o.pskSize), o.id, o.channelNum, uint32_t(o.aead), o.radio.region, o.radio.preset, o.radio.bandwidth,
              o.radio.spread, o.radio.coding, o.radio.slot, o.radio.offset, o.radio.frequency, uint32_t(o.radio.usePreset)})
            add(n);
        return value ? value : 1;
    }
    Error prepare(unsigned, Offer &out) const override
    {
        if (!writable)
            return Error::Unavailable;
        out = source;
        return Error::None;
    }
    Error inspect(const Offer &o, unsigned &slot) const override
    {
        if (!writable)
            return Error::Unavailable;
        if (o.radio.slot != source.radio.slot)
            return Error::Incompatible;
        if (installed)
            return Error::Duplicate;
        slot = 2;
        return Error::None;
    }
    Error persist(const Offer &, unsigned slot) override
    {
        if (failSave)
            return Error::Storage;
        assert(slot == 2);
        installed = true;
        ++writes;
        return Error::None;
    }
    bool send(uint32_t to, const Key &, const uint8_t *p, size_t n) override
    {
        if (failSend)
            return false;
        queue->push_back({id, to, own, std::vector<uint8_t>(p, p + n)});
        return true;
    }
    void receive(const Frame &f, bool pki = true) { session.receive(f.from, f.to, pki, f.key, f.bytes.data(), f.bytes.size()); }
};
inline void deliver(std::deque<Frame> &q, Peer &a, Peer &b)
{
    while (!q.empty()) {
        Frame f = q.front();
        q.pop_front();
        (f.to == a.id ? a : b).receive(f);
    }
}
} // namespace invite_test
