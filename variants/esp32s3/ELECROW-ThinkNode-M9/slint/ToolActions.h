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
    enum class Result : uint8_t { Idle, Running, Complete, Stopped, Blocked, Failed, Timeout };
    struct Gate {
        Mode page = Mode::Idle;
        bool awake = false, locked = false, tx = false;
    };
    struct Contact {
        uint32_t node = 0, at = 0;
    };
    struct ScanSample {
        uint32_t node = 0, request = 0, at = 0;
        int rssi = 0;
        float snr = 0;
    };
    static constexpr uint32_t detectorPeriodMs = 60000, scanPeriodMs = 5000, scanTimeoutMs = 30000;
    static constexpr unsigned repeatedScans = 6, contactCapacity = 8;

  private:
    struct ScanRequest {
        uint32_t id = 0, at = 0;
    };
    Mode running = Mode::Idle;
    Result result = Result::Idle;
    uint32_t deadline = 0, target = 0, heard = 0, heardAt = 0;
    uint8_t channel = 0;
    unsigned attempts = 0, requested = 0, pendingUsed = 0, responses = 0, timeouts = 0;
    std::array<ScanRequest, repeatedScans> pending{};
    std::array<ScanSample, repeatedScans> samples{};
    std::array<Contact, contactCapacity> contacts{};
    unsigned contactNext = 0, contactCount = 0;

    static bool allowed(Mode mode, const Gate &gate) { return gate.page == mode && gate.awake && !gate.locked && gate.tx; }

    void finish(Result outcome)
    {
        running = Mode::Idle;
        pendingUsed = 0;
        result = outcome;
    }
    void removeRequest(unsigned index)
    {
        for (unsigned i = index + 1; i < pendingUsed; ++i)
            pending[i - 1] = pending[i];
        --pendingUsed;
    }
    bool expireRequests(uint32_t now)
    {
        bool changed = false;
        for (unsigned i = 0; i < pendingUsed;) {
            if (uint32_t(now - pending[i].at) >= scanTimeoutMs) {
                removeRequest(i);
                ++timeouts;
                changed = true;
            } else {
                ++i;
            }
        }
        return changed;
    }
    void finishScanIfDone()
    {
        if (attempts >= requested && !pendingUsed)
            finish(responses ? Result::Complete : Result::Timeout);
    }

  public:
    Mode mode() const { return running; }
    Result state() const { return result; }
    uint32_t peer() const { return target; }
    uint32_t pendingRequest() const { return pendingUsed ? pending[pendingUsed - 1].id : 0; }
    unsigned pendingCount() const { return pendingUsed; }
    unsigned responseCount() const { return responses; }
    unsigned timeoutCount() const { return timeouts; }
    uint32_t lastHeard() const { return heard; }
    uint32_t lastHeardAt() const { return heardAt; }
    const ScanSample *scanSample() const { return responses ? &samples[responses - 1] : nullptr; }
    const ScanSample *scanSample(unsigned index) const { return index < responses ? &samples[index] : nullptr; }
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
        const bool wasRunning = running != Mode::Idle;
        if (wasRunning)
            finish(Result::Stopped);
        if (target && requested) {
            target = 0;
            attempts = requested = responses = timeouts = 0;
            if (!wasRunning)
                result = Result::Idle;
        }
    }

    template <class Transport> bool startDetector(uint32_t now, const Gate &gate, Transport &transport)
    {
        finish(Result::Idle);
        attempts = requested = responses = timeouts = 0;
        target = heard = heardAt = 0;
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
        responses = timeouts = 0;
        if (!allowed(Mode::Scanner, gate) || !peer || peer == UINT32_MAX || peer == own || peerChannel >= 8) {
            finish(Result::Blocked);
            return false;
        }
        channel = uint8_t(peerChannel);
        const auto id = transport.requestPosition(peer, channel);
        if (!id) {
            finish(Result::Failed);
            return false;
        }
        attempts = 1;
        pending[pendingUsed++] = {id, now};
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
        if (running == Mode::Detector) {
            if (!Throttle::deadlinePassedAt(now, deadline))
                return false;
            if (!transport.detectorPing()) {
                finish(Result::Failed);
                return true;
            }
            ++attempts;
            deadline = now + detectorPeriodMs;
            return true;
        }
        bool changed = expireRequests(now);
        if (attempts < requested && Throttle::deadlinePassedAt(now, deadline)) {
            const auto id = transport.requestPosition(target, channel);
            bool duplicate = false;
            for (unsigned i = 0; i < pendingUsed; ++i)
                duplicate |= pending[i].id == id;
            if (!id || duplicate || pendingUsed == pending.size()) {
                finish(Result::Failed);
                return true;
            }
            pending[pendingUsed++] = {id, now};
            deadline = now + scanPeriodMs;
            ++attempts;
            changed = true;
        }
        if (attempts >= requested && !pendingUsed) {
            finishScanIfDone();
            changed = true;
        }
        return changed;
    }

    bool observeScan(uint32_t from, uint32_t to, uint32_t id, uint32_t own, int rssi, float snr, bool direct, uint32_t now)
    {
        if (running != Mode::Scanner || !id || from != target || to != own || !direct)
            return false;
        expireRequests(now);
        unsigned index = 0;
        while (index < pendingUsed && pending[index].id != id)
            ++index;
        if (index == pendingUsed) {
            finishScanIfDone();
            return false;
        }
        removeRequest(index);
        samples[responses] = {from, id, now, rssi, snr};
        ++responses;
        finishScanIfDone();
        return true;
    }

    bool observe(uint32_t from, uint32_t to, unsigned port, uint32_t own, uint32_t now)
    {
        if (running != Mode::Detector || !own || own == UINT32_MAX)
            return false;
        uint32_t observed = from && from != own && from != UINT32_MAX ? from : 0;
        if (to && to != own && to != UINT32_MAX)
            observed = to;
        if (observed) {
            heard = observed;
            heardAt = now;
        }
        if (port != 4 || !from || from == own || from == UINT32_MAX || to != own)
            return observed != 0;
        contacts[contactNext] = {from, now};
        contactNext = (contactNext + 1) % contactCapacity;
        if (contactCount < contactCapacity)
            ++contactCount;
        finish(Result::Complete);
        return true;
    }
};
} // namespace flipctl::tools
