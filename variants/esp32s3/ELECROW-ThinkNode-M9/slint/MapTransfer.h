#pragma once
#include "../../../../src/mesh/Throttle.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace flipctl
{
enum class MapTransferPhase : uint8_t { Stopped, Listening, Ready, Receiving, Complete, Error };
enum class MapTransferError : uint8_t { None, Network, Storage, InvalidMap, Timeout, Authentication };
struct MapTransferStatus {
    bool active = false;
    MapTransferPhase phase = MapTransferPhase::Stopped;
    MapTransferError error = MapTransferError::None;
    uint32_t bytes = 0;
    char address[16]{};
    char pin[9]{};
};

struct MapFiles {
    static constexpr const char *directory = "/Garmin";
    static constexpr const char *current = "/Garmin/gmapsupp.img";
    static constexpr const char *staging = "/Garmin/.m9map.part";
    static constexpr const char *previous = "/Garmin/.m9map.prev";
    enum class Commit { Complete, PreviousRetained, Failed, RecoveryNeeded };

    template <class Store> static bool recover(Store &store)
    {
        if (store.exists(previous)) {
            if (store.exists(current) || !store.rename(previous, current))
                return false;
        }
        return !store.exists(staging) || store.remove(staging);
    }
    template <class Store> static Commit commit(Store &store)
    {
        if (!store.exists(staging) || store.exists(previous))
            return Commit::Failed;
        const bool hadCurrent = store.exists(current);
        if (hadCurrent && !store.rename(current, previous))
            return Commit::Failed;
        if (!store.rename(staging, current)) {
            if (hadCurrent && !store.rename(previous, current))
                return Commit::RecoveryNeeded;
            return Commit::Failed;
        }
        return hadCurrent && !store.remove(previous) ? Commit::PreviousRetained : Commit::Complete;
    }
};

class MapImageCheck
{
  public:
    enum class State : uint8_t { Pending, Valid, Invalid };

  private:
    struct Section {
        uint32_t start = 0, length = 0;
    };
    enum class Step : uint8_t { Header, Directory, Tre, Rgn, Lbl, Levels, Done, Failed };
    Step step = Step::Header;
    Section tre, rgn, lbl;
    std::array<uint8_t, 512> bytes{};
    char family[8]{};
    bool hasFamily = false;
    uint32_t block = 0, offset = 0, limit = 0, levels = 0, levelBytes = 0, subdivisions = 0;

    static uint32_t number(const uint8_t *p, unsigned size)
    {
        uint32_t value = 0;
        for (unsigned i = 0; i < size; ++i)
            value |= uint32_t(p[i]) << (8 * i);
        return value;
    }
    static int32_t signed24(const uint8_t *p)
    {
        const auto value = number(p, 3);
        return int32_t(value ^ 0x800000) - 0x800000;
    }
    static bool sectionData(const uint8_t *p, const Section &section)
    {
        const auto start = number(p + 21, 4), size = number(p + 25, 4);
        return start <= section.length && size <= section.length - start;
    }
    State fail()
    {
        step = Step::Failed;
        return State::Invalid;
    }
    State finishDirectory()
    {
        if (!tre.length || !rgn.length || !lbl.length)
            return fail();
        step = Step::Tre;
        return State::Pending;
    }

  public:
    template <class Source> State advance(Source &source)
    {
        if (step == Step::Done)
            return State::Valid;
        if (step == Step::Failed)
            return State::Invalid;
        if (step == Step::Header) {
            if (source.size() < 1024 || source.size() > 1024u * 1024u * 1024u || !source.read(0, bytes.data(), bytes.size()) ||
                bytes[0] || std::memcmp(bytes.data() + 16, "DSKIMG", 6))
                return fail();
            const unsigned exponent = bytes[97] + bytes[98];
            if (exponent < 9 || exponent > 20 || !bytes[64])
                return fail();
            block = 1u << exponent;
            offset = uint32_t(bytes[64]) * 512;
            limit = std::min<uint32_t>(source.size(), 1024 * 1024);
            if (offset > limit || 512 > limit - offset)
                return fail();
            step = Step::Directory;
            return State::Pending;
        }
        if (step == Step::Directory) {
            if (offset > limit || 512 > limit - offset)
                return finishDirectory();
            if (!source.read(offset, bytes.data(), bytes.size()))
                return fail();
            offset += 512;
            if (bytes[0] != 1)
                return finishDirectory();
            const auto length = number(bytes.data() + 12, 4);
            if (bytes[16]) {
                if (!bytes[17])
                    limit = std::min(limit, length);
                return State::Pending;
            }
            auto *section = !std::memcmp(bytes.data() + 9, "TRE", 3)   ? &tre
                            : !std::memcmp(bytes.data() + 9, "RGN", 3) ? &rgn
                            : !std::memcmp(bytes.data() + 9, "LBL", 3) ? &lbl
                                                                       : nullptr;
            if (!section)
                return State::Pending;
            if (!hasFamily) {
                std::memcpy(family, bytes.data() + 1, sizeof(family));
                hasFamily = true;
            }
            if (std::memcmp(family, bytes.data() + 1, sizeof(family)))
                return fail();
            const uint64_t start = uint64_t(number(bytes.data() + 32, 2)) * block;
            if (!bytes[17]) {
                if (!length || section->length || start + length > source.size())
                    return fail();
                *section = {uint32_t(start), length};
            } else if (!section->length) {
                return fail();
            }
            for (unsigned j = 0; j < 240; ++j) {
                const uint64_t at = uint64_t(240 * bytes[17] + j) * block;
                if (at >= section->length)
                    break;
                if (uint64_t(number(bytes.data() + 32 + j * 2, 2)) * block != section->start + at)
                    return fail();
            }
            return State::Pending;
        }
        if (step == Step::Tre) {
            if (tre.length < 64 || !source.read(tre.start, bytes.data(), 64) || bytes[13])
                return fail();
            const auto n = signed24(bytes.data() + 21), e = signed24(bytes.data() + 24);
            const auto s = signed24(bytes.data() + 27), w = signed24(bytes.data() + 30);
            if (n <= s || e <= w || n > 4194304 || s < -4194304)
                return fail();
            levels = number(bytes.data() + 33, 4);
            levelBytes = number(bytes.data() + 37, 4);
            subdivisions = number(bytes.data() + 41, 4);
            if (!levelBytes || levelBytes > 64 || levelBytes % 4 || levels > tre.length || levelBytes > tre.length - levels ||
                subdivisions > tre.length)
                return fail();
            step = Step::Rgn;
            return State::Pending;
        }
        if (step == Step::Rgn) {
            if (rgn.length < 32 || !source.read(rgn.start, bytes.data(), 32) || !sectionData(bytes.data(), rgn))
                return fail();
            step = Step::Lbl;
            return State::Pending;
        }
        if (step == Step::Lbl) {
            if (lbl.length < 32 || !source.read(lbl.start, bytes.data(), 32) || bytes[30] != 9 || bytes[29] > 8 ||
                !sectionData(bytes.data(), lbl))
                return fail();
            step = Step::Levels;
            return State::Pending;
        }
        if (!source.read(tre.start + levels, bytes.data(), levelBytes))
            return fail();
        uint64_t end = subdivisions;
        bool visible = false;
        for (unsigned i = 0; i < levelBytes; i += 4) {
            const unsigned resolution = bytes[i + 1], count = number(bytes.data() + i + 2, 2);
            if (resolution < 12 || resolution > 24 || count > 8192)
                return fail();
            visible |= !(bytes[i] & 128);
            end += uint64_t(count) * (i + 4 == levelBytes ? 14 : 16);
        }
        if (!visible || end + 3 > tre.length)
            return fail();
        step = Step::Done;
        return State::Valid;
    }
};

class MapTransfer
{
  public:
    static constexpr uint16_t controlPort = 2121, passivePort = 2122;
    static constexpr uint32_t serviceMs = 30 * 60 * 1000, controlIdleMs = 60 * 1000, dataIdleMs = 30 * 1000;
    static constexpr uint32_t maxBytes = 1024u * 1024u * 1024u;
    static constexpr unsigned maxFailures = 3;
    enum class Action : uint8_t { Reply, Passive, ExtendedPassive, Store, Quit, Stop };
    struct Reply {
        unsigned code;
        const char *message;
        Action action = Action::Reply;
    };

  private:
    MapTransferStatus state{};
    uint32_t started = 0, controlActivity = 0, dataActivity = 0;
    unsigned failures = 0;
    bool client = false, user = false, authenticated = false, passive = false;

    static bool equalPin(const char *candidate, const char (&pin)[9])
    {
        if (std::strlen(candidate) != 8)
            return false;
        unsigned diff = 0;
        for (unsigned i = 0; i < 8; ++i)
            diff |= unsigned(uint8_t(candidate[i]) ^ uint8_t(pin[i]));
        return diff == 0;
    }
    Reply denied()
    {
        user = authenticated = passive = false;
        if (++failures >= maxFailures) {
            stop(MapTransferError::Authentication);
            return {421, "Session closed", Action::Stop};
        }
        return {530, "Login incorrect"};
    }
    static bool word(const char *actual, const char *expected)
    {
        while (*actual && *expected) {
            const unsigned c = uint8_t(*actual++);
            if ((c >= 'a' && c <= 'z' ? c - 32 : c) != unsigned(uint8_t(*expected++)))
                return false;
        }
        return !*actual && !*expected;
    }

  public:
    bool start(uint32_t now, uint32_t pin, const char *address)
    {
        if (pin < 10000000 || pin > 99999999 || !address || !*address || std::strlen(address) >= sizeof(state.address))
            return false;
        state = {};
        state.active = true;
        state.phase = MapTransferPhase::Listening;
        std::snprintf(state.pin, sizeof(state.pin), "%08u", unsigned(pin));
        std::memcpy(state.address, address, std::strlen(address) + 1);
        started = controlActivity = dataActivity = now;
        failures = 0;
        client = user = authenticated = passive = false;
        return true;
    }
    void stop(MapTransferError error = MapTransferError::None)
    {
        state.active = false;
        state.phase = error == MapTransferError::None ? MapTransferPhase::Stopped : MapTransferPhase::Error;
        state.error = error;
        std::memset(state.pin, 0, sizeof(state.pin));
        std::memset(state.address, 0, sizeof(state.address));
        client = user = authenticated = passive = false;
    }
    void completeAndStop(MapTransferError error = MapTransferError::None)
    {
        stop(error);
        state.phase = MapTransferPhase::Complete;
    }
    MapTransferStatus status() const { return state; }
    bool active() const { return state.active; }
    bool uploading() const { return state.phase == MapTransferPhase::Receiving; }
    bool loggedIn() const { return authenticated; }
    bool passiveReady() const { return passive; }
    bool serviceExpired(uint32_t now) const { return state.active && Throttle::deadlinePassedAt(now, started + serviceMs); }
    bool controlExpired(uint32_t now) const { return client && Throttle::deadlinePassedAt(now, controlActivity + controlIdleMs); }
    bool dataExpired(uint32_t now) const { return uploading() && Throttle::deadlinePassedAt(now, dataActivity + dataIdleMs); }
    void connect(uint32_t now)
    {
        client = true;
        user = authenticated = passive = false;
        controlActivity = now;
        state.phase = MapTransferPhase::Listening;
    }
    void disconnect()
    {
        client = user = authenticated = passive = false;
        if (state.active)
            state.phase = MapTransferPhase::Listening;
    }
    void passiveClosed() { passive = false; }
    void beginData(uint32_t now)
    {
        state.phase = MapTransferPhase::Receiving;
        state.bytes = 0;
        dataActivity = now;
    }
    bool dataBytes(uint32_t bytes, uint32_t now)
    {
        if (!uploading() || bytes > maxBytes - state.bytes)
            return false;
        state.bytes += bytes;
        dataActivity = now;
        return true;
    }
    void finished(bool success, MapTransferError error = MapTransferError::None)
    {
        passive = false;
        state.phase = success ? MapTransferPhase::Complete : MapTransferPhase::Ready;
        state.error = success ? MapTransferError::None : error;
    }
    Reply command(char *line, uint32_t now)
    {
        if (!state.active || !client || !line)
            return {421, "Service unavailable", Action::Stop};
        controlActivity = now;
        char *arg = line;
        while (*arg && *arg != ' ')
            ++arg;
        if (*arg) {
            *arg++ = 0;
            while (*arg == ' ')
                ++arg;
        }
        if (word(line, "QUIT"))
            return {221, "Goodbye", Action::Quit};
        if (uploading())
            return {450, "Transfer in progress"};
        if (word(line, "USER")) {
            user = std::strcmp(arg, "map") == 0;
            authenticated = passive = false;
            return user ? Reply{331, "Password required"} : denied();
        }
        if (word(line, "PASS")) {
            if (!user)
                return {503, "Send USER first"};
            if (!equalPin(arg, state.pin))
                return denied();
            authenticated = true;
            state.phase = MapTransferPhase::Ready;
            return {230, "Logged in"};
        }
        if (!authenticated)
            return {530, "Login required"};
        if (word(line, "SYST"))
            return {215, "UNIX Type: L8"};
        if (word(line, "FEAT"))
            return {211, "No optional features"};
        if (word(line, "NOOP"))
            return {200, "OK"};
        if (word(line, "PWD") || word(line, "XPWD"))
            return {257, "\"/Garmin\""};
        if (word(line, "TYPE"))
            return word(arg, "I") ? Reply{200, "Binary"} : Reply{504, "Binary only"};
        if (word(line, "CWD"))
            return (!std::strcmp(arg, "/Garmin") || !std::strcmp(arg, ".")) ? Reply{250, "OK"} : Reply{550, "Not allowed"};
        if (word(line, "PASV")) {
            passive = true;
            return {227, "Passive", Action::Passive};
        }
        if (word(line, "EPSV")) {
            passive = true;
            return {229, "Extended passive", Action::ExtendedPassive};
        }
        if (word(line, "STOR")) {
            if (std::strcmp(arg, "gmapsupp.img") && std::strcmp(arg, "/Garmin/gmapsupp.img"))
                return {550, "Not allowed"};
            return passive ? Reply{150, "Opening data", Action::Store} : Reply{425, "Use passive mode"};
        }
        return {502, "Not supported"};
    }
};
} // namespace flipctl
