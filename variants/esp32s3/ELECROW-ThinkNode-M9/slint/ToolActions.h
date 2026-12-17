#pragma once
#include "../../../../src/mesh/Throttle.h"
#include <array>
#include <cstdint>

namespace flipctl::tools
{
class ActiveTools
{
  public:
    enum class Mode : uint8_t { Idle, Detector, Scanner };
    enum class Result : uint8_t { Idle, Running, Complete, Stopped, Blocked, Failed };
    struct Gate {
        Mode page = Mode::Idle;
        bool awake = false, locked = false, tx = false;
    };
    struct Contact {
        uint32_t node = 0, at = 0;
    };
    static constexpr uint32_t detectorPeriodMs = 60000, scanPeriodMs = 5000;
    static constexpr unsigned repeatedScans = 6, contactCapacity = 8;

  private:
    Mode running = Mode::Idle;
    Result result = Result::Idle;
    uint32_t deadline = 0, target = 0;
    uint8_t channel = 0;
    unsigned attempts = 0, requested = 0;
    std::array<Contact, contactCapacity> contacts{};
    unsigned contactNext = 0, contactCount = 0;

    static bool allowed(Mode mode, const Gate &gate) { return gate.page == mode && gate.awake && !gate.locked && gate.tx; }

    void finish(Result outcome)
    {
        running = Mode::Idle;
        result = outcome;
    }

  public:
    Mode mode() const { return running; }
    Result state() const { return result; }
    uint32_t peer() const { return target; }
    unsigned sent() const { return attempts; }
    unsigned total() const { return requested; }
    unsigned confirmed() const { return contactCount; }
    const Contact *contact(unsigned index) const
    {
        return index < contactCount ? &contacts[(contactNext + contactCapacity - 1 - index) % contactCapacity] : nullptr;
    }
    void clearContacts() { contactNext = contactCount = 0; }
    void stop()
    {
        if (running != Mode::Idle)
            finish(Result::Stopped);
    }

    template <class Transport> bool startDetector(uint32_t now, const Gate &gate, Transport &transport)
    {
        finish(Result::Idle);
        attempts = requested = 0;
        target = 0;
        if (!allowed(Mode::Detector, gate)) {
            finish(Result::Blocked);
            return false;
        }
        if (!transport.detectorPing()) {
            finish(Result::Failed);
            return false;
        }
        running = Mode::Detector;
        result = Result::Running;
        attempts = 1;
        deadline = now + detectorPeriodMs;
        return true;
    }

    template <class Transport>
    bool startScan(uint32_t now, uint32_t peer, unsigned peerChannel, uint32_t own, bool repeat, const Gate &gate,
                   Transport &transport)
    {
        finish(Result::Idle);
        attempts = 0;
        requested = repeat ? repeatedScans : 1;
        target = peer;
        if (!allowed(Mode::Scanner, gate) || !peer || peer == UINT32_MAX || peer == own || peerChannel >= 8) {
            finish(Result::Blocked);
            return false;
        }
        channel = uint8_t(peerChannel);
        if (!transport.requestPosition(peer, channel)) {
            finish(Result::Failed);
            return false;
        }
        attempts = 1;
        if (!repeat) {
            finish(Result::Complete);
            return true;
        }
        running = Mode::Scanner;
        result = Result::Running;
        deadline = now + scanPeriodMs;
        return true;
    }

    template <class Transport> bool tick(uint32_t now, const Gate &gate, Transport &transport)
    {
        if (running == Mode::Idle)
            return false;
        if (!allowed(running, gate)) {
            finish(Result::Stopped);
            return false;
        }
        if (!Throttle::deadlinePassedAt(now, deadline))
            return false;
        const bool sent = running == Mode::Detector ? transport.detectorPing() : transport.requestPosition(target, channel);
        if (!sent) {
            finish(Result::Failed);
            return false;
        }
        ++attempts;
        if (running == Mode::Scanner && attempts >= requested)
            finish(Result::Complete);
        else
            deadline = now + (running == Mode::Detector ? detectorPeriodMs : scanPeriodMs);
        return true;
    }

    bool observe(uint32_t from, uint32_t to, unsigned port, uint32_t own, uint32_t now)
    {
        if (running != Mode::Detector || port != 4 || !own || own == UINT32_MAX || !from || from == own || from == UINT32_MAX ||
            to != own)
            return false;
        contacts[contactNext] = {from, now};
        contactNext = (contactNext + 1) % contactCapacity;
        if (contactCount < contactCapacity)
            ++contactCount;
        finish(Result::Complete);
        return true;
    }
};
} // namespace flipctl::tools
