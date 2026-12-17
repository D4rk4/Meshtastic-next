#include "configuration.h"
#if HAS_SCREEN || defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS)
#include "FSCommon.h"
#include "MessageStore.h"
#include "NodeDB.h"
#include "SPILock.h"
#include "SafeFile.h"
#include "Throttle.h"
#include "UptimeClock.h"
#include "gps/RTC.h"
#include "memory/MemAudit.h"
#include <cstring> // memcpy
#ifdef M9_SLINT
#include "power/PowerHAL.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <esp_heap_caps.h>
#include <new>
#endif

#ifndef MESSAGE_TEXT_POOL_SIZE
#define MESSAGE_TEXT_POOL_SIZE (MAX_MESSAGES_SAVED * MAX_MESSAGE_SIZE)
#endif

// Default autosave interval 2 hours, override per device later with -DMESSAGE_AUTOSAVE_INTERVAL_SEC=300 (etc)
#ifndef MESSAGE_AUTOSAVE_INTERVAL_SEC
#define MESSAGE_AUTOSAVE_INTERVAL_SEC (2 * 60 * 60)
#endif

// Global message text pool and state
static char *g_messagePool = nullptr;
static size_t g_poolWritePos = 0;
#ifdef M9_SLINT
static constexpr size_t M9_TEXT_SLOTS = MAX_MESSAGES_SAVED + 1;
static_assert(MESSAGE_TEXT_POOL_SIZE >= M9_TEXT_SLOTS * MAX_MESSAGE_SIZE, "M9 message pool needs one spare slot");
static_assert(M9_TEXT_SLOTS * MAX_MESSAGE_SIZE <= UINT16_MAX, "M9 message offsets must fit uint16_t");
static bool g_m9TextSlots[M9_TEXT_SLOTS]{};

static void releaseM9TextSlot(const std::deque<StoredMessage> &messages, uint16_t offset)
{
    if (offset % MAX_MESSAGE_SIZE || offset >= M9_TEXT_SLOTS * MAX_MESSAGE_SIZE)
        return;
    for (const auto &message : messages)
        if (message.textOffset == offset)
            return;
    g_m9TextSlots[offset / MAX_MESSAGE_SIZE] = false;
    if (g_messagePool)
        std::memset(g_messagePool + offset, 0, MAX_MESSAGE_SIZE);
}
#endif

#ifdef M9_SLINT
namespace
{
constexpr size_t M9_HISTORY_CAPACITY = 384;
constexpr size_t M9_HISTORY_PER_CHAT = 100;
constexpr size_t M9_HISTORY_IMPORT_LIMIT = 180;
constexpr size_t M9_HISTORY_SEGMENT_SIZE = 50 * 1024;
constexpr uint32_t M9_HISTORY_MAGIC = 0x4d394831;

enum class M9Event : uint8_t { Segment = 1, Message, DeleteChat, DeleteNode, Clear, Begin, Commit, Ack, DeleteOne, Timestamp };
enum : uint8_t { M9_BOOT_RELATIVE = 1, M9_SIGNED = 2, M9_IMPORT = 4, M9_MIGRATION = 8 };

struct __attribute__((packed)) M9Frame {
    uint32_t magic = M9_HISTORY_MAGIC, sequence = 0, timestamp = 0, sender = 0, dest = 0, packetId = 0;
    uint16_t length = 0;
    uint8_t channel = 0, status = 0, flags = 0, kind = 0;
    uint32_t checksum = 0;
};

struct M9Row {
    M9Frame frame{};
    char text[MAX_MESSAGE_SIZE]{};
    uint8_t segment = 255;
    bool pending = false;
    bool statusPending = false;
    bool timePending = false;
    bool currentBoot = false;
};

uint32_t m9Hash(const uint8_t *bytes, size_t count, uint32_t hash = 2166136261U)
{
    for (size_t i = 0; i < count; ++i)
        hash = (hash ^ bytes[i]) * 16777619U;
    return hash;
}

uint32_t m9Checksum(const M9Frame &f, const char *text)
{
    return m9Hash(reinterpret_cast<const uint8_t *>(text), f.length,
                  m9Hash(reinterpret_cast<const uint8_t *>(&f), offsetof(M9Frame, checksum)));
}

uint32_t m9Conversation(const M9Frame &f, uint32_t own)
{
    return f.dest == 0 || f.dest == UINT32_MAX ? f.channel : (f.sender == own ? f.dest : f.sender);
}

class M9History
{
    M9Row *rows = nullptr;
    size_t first = 0, used = 0;
    std::string paths[2];
    uint32_t generations[2]{}, next = 1;
    size_t ends[2]{};
    bool present[2]{}, damaged[2]{}, initialized = false, fault = false, lost = false, corrupt = false;
    unsigned active = 0;

    M9Row &at(size_t index) { return rows[(first + index) % M9_HISTORY_CAPACITY]; }
    const M9Row &at(size_t index) const { return rows[(first + index) % M9_HISTORY_CAPACITY]; }

    void rememberSequence(uint32_t value)
    {
        if (value >= next && value != UINT32_MAX)
            next = value + 1;
    }

    template <class Predicate> void erase(Predicate pred)
    {
        size_t kept = 0;
        for (size_t i = 0; i < used; ++i) {
            if (pred(at(i)))
                continue;
            if (kept != i)
                at(kept) = at(i);
            ++kept;
        }
        used = kept;
    }

    void add(const M9Frame &frame, const char *text, unsigned segment, bool pending, bool prepend, bool currentBoot = false)
    {
        if (!rows)
            return;
        if (used == M9_HISTORY_CAPACITY) {
            if (prepend)
                return;
            lost |= at(0).pending;
            first = (first + 1) % M9_HISTORY_CAPACITY;
            --used;
        }
        if (prepend)
            first = (first + M9_HISTORY_CAPACITY - 1) % M9_HISTORY_CAPACITY;
        auto &row = at(prepend ? 0 : used);
        row.frame = frame;
        if (frame.length)
            std::memcpy(row.text, text, frame.length);
        row.text[frame.length] = '\0';
        row.segment = segment;
        row.pending = pending;
        row.statusPending = false;
        row.timePending = false;
        row.currentBoot = currentBoot;
        ++used;
        rememberSequence(frame.sequence);
    }

    void apply(const M9Frame &frame, const char *text, unsigned segment, uint32_t own, bool pending = false)
    {
        switch (static_cast<M9Event>(frame.kind)) {
        case M9Event::Message:
            add(frame, text, segment, pending, frame.flags & M9_IMPORT);
            break;
        case M9Event::DeleteChat:
            erase([&](const M9Row &row) { return m9Conversation(row.frame, own) == frame.dest; });
            break;
        case M9Event::DeleteNode:
            erase([&](const M9Row &row) {
                return row.frame.sender == frame.dest ||
                       ((row.frame.dest != 0 && row.frame.dest != UINT32_MAX) && m9Conversation(row.frame, own) == frame.dest);
            });
            break;
        case M9Event::Clear:
            used = first = 0;
            break;
        case M9Event::Ack:
            for (size_t i = used; i; --i) {
                auto &row = at(i - 1);
                if (row.frame.sequence == frame.sequence) {
                    row.frame.status = frame.status;
                    break;
                }
            }
            break;
        case M9Event::Timestamp:
            for (size_t i = used; i; --i) {
                auto &row = at(i - 1);
                if (row.frame.sequence == frame.sequence) {
                    row.frame.timestamp = frame.timestamp;
                    row.frame.flags &= ~M9_BOOT_RELATIVE;
                    break;
                }
            }
            break;
        case M9Event::DeleteOne:
            erase([&](const M9Row &row) { return row.frame.sequence == frame.sequence; });
            break;
        default:
            break;
        }
    }

#if ENABLE_MESSAGE_PERSISTENCE && defined(FSCom)
    static bool readFrame(File &file, M9Frame &frame, char *text)
    {
        if (file.read(reinterpret_cast<uint8_t *>(&frame), sizeof(frame)) != sizeof(frame) || frame.magic != M9_HISTORY_MAGIC ||
            frame.length >= MAX_MESSAGE_SIZE || frame.kind < uint8_t(M9Event::Segment) ||
            frame.kind > uint8_t(M9Event::Timestamp) || (frame.kind != uint8_t(M9Event::Message) && frame.length != 0))
            return false;
        if (frame.length && file.read(reinterpret_cast<uint8_t *>(text), frame.length) != frame.length)
            return false;
        text[frame.length] = '\0';
        return frame.checksum == m9Checksum(frame, text);
    }

    static bool writeFrame(File &file, M9Frame frame, const char *text)
    {
        frame.checksum = m9Checksum(frame, text);
        return file.write(reinterpret_cast<const uint8_t *>(&frame), sizeof(frame)) == sizeof(frame) &&
               (!frame.length || file.write(reinterpret_cast<const uint8_t *>(text), frame.length) == frame.length);
    }

    bool repair(unsigned segment)
    {
        if (!damaged[segment])
            return true;
        if (!powerHAL_isPowerLevelSafe())
            return false;
        const std::string temporary = paths[segment] + ".repair";
        uint32_t expected = 2166136261U, observed = 2166136261U;
        size_t copied = 0;
        bool ok = true;
        {
            concurrency::LockGuard guard(spiLock);
            FSCom.remove(temporary.c_str());
            auto input = FSCom.open(paths[segment].c_str(), FILE_O_READ);
            auto output = FSCom.open(temporary.c_str(), FILE_O_WRITE);
            if (!input || !output)
                ok = false;
            uint8_t bytes[256];
            while (ok && copied < ends[segment]) {
                const size_t want = std::min(sizeof(bytes), ends[segment] - copied);
                ok = input.read(bytes, want) == want && output.write(bytes, want) == want;
                if (ok) {
                    expected = m9Hash(bytes, want, expected);
                    copied += want;
                }
            }
            if (output)
                output.flush();
            input.close();
            output.close();
            auto verify = FSCom.open(temporary.c_str(), FILE_O_READ);
            if (!verify || verify.size() != ends[segment])
                ok = false;
            size_t checked = 0;
            while (ok && checked < ends[segment]) {
                const size_t want = std::min(sizeof(bytes), ends[segment] - checked);
                ok = verify.read(bytes, want) == want;
                if (ok) {
                    observed = m9Hash(bytes, want, observed);
                    checked += want;
                }
            }
            verify.close();
        }
        if (!ok || expected != observed || !renameFile(temporary.c_str(), paths[segment].c_str()))
            return false;
        damaged[segment] = false;
        return true;
    }

    bool append(const M9Frame &frame, const char *text)
    {
        const size_t size = sizeof(frame) + frame.length;
        if (!powerHAL_isPowerLevelSafe() || !initialized || size > M9_HISTORY_SEGMENT_SIZE - sizeof(M9Frame) || !repair(active))
            return false;
        if (ends[active] + size > M9_HISTORY_SEGMENT_SIZE) {
            const unsigned target = active ^ 1U;
            const uint32_t generation = generations[active] + 1;
            if (!generation)
                return false;
            size_t written = 0;
            if (!rewrite(
                    target, 0,
                    [&](Writer &writer) {
                        M9Frame header{};
                        header.kind = uint8_t(M9Event::Segment);
                        header.timestamp = generation;
                        writer.frame(header, "");
                        writer.frame(frame, text);
                    },
                    written)) {
                fault = true;
                return false;
            }
            erase([&](const M9Row &row) { return !row.pending && row.segment == target; });
            active = target;
            generations[target] = generation;
            ends[target] = written;
            present[target] = true;
            damaged[target] = false;
            fault = false;
            return true;
        }
        bool ok = false;
        {
            concurrency::LockGuard guard(spiLock);
            auto file = FSCom.open(paths[active].c_str(), FILE_APPEND);
            if (file && file.size() == ends[active]) {
                ok = writeFrame(file, frame, text);
                file.flush();
                ok = ok && file.size() == ends[active] + size;
            }
            file.close();
            if (ok) {
                auto check = FSCom.open(paths[active].c_str(), FILE_O_READ);
                M9Frame read{};
                char copy[MAX_MESSAGE_SIZE];
                auto expected = frame;
                expected.checksum = m9Checksum(expected, text);
                ok = check && check.seek(ends[active]) && readFrame(check, read, copy) &&
                     !std::memcmp(&read, &expected, sizeof(read)) && (!read.length || !std::memcmp(copy, text, read.length));
                check.close();
            }
        }
        if (!ok) {
            damaged[active] = true;
            fault = true;
            return false;
        }
        ends[active] += size;
        fault = false;
        return true;
    }

    bool replaySegment(unsigned segment, uint32_t own)
    {
        concurrency::LockGuard guard(spiLock);
        auto file = FSCom.open(paths[segment].c_str(), FILE_O_READ);
        if (!file)
            return false;
        M9Frame frame{};
        char text[MAX_MESSAGE_SIZE];
        if (!readFrame(file, frame, text) || frame.kind != uint8_t(M9Event::Segment))
            return false;
        size_t good = file.position();
        const size_t total = file.size();
        bool batch = false;
        size_t batchStart = 0, batchBody = 0;
        uint32_t batchId = 0;
        unsigned entries = 0;
        while (file.position() < total) {
            const size_t before = file.position();
            if (!readFrame(file, frame, text)) {
                damaged[segment] = true;
                good = batch ? batchStart : before;
                break;
            }
            const auto kind = static_cast<M9Event>(frame.kind);
            if (batch) {
                if (kind == M9Event::Message && ++entries <= M9_HISTORY_PER_CHAT)
                    continue;
                if (kind != M9Event::Commit || frame.sequence != batchId || frame.sender != entries) {
                    damaged[segment] = true;
                    good = batchStart;
                    break;
                }
                const size_t end = file.position();
                if (!file.seek(batchBody))
                    return false;
                for (unsigned i = 0; i < entries; ++i) {
                    if (!readFrame(file, frame, text))
                        return false;
                    apply(frame, text, segment, own);
                }
                if (!file.seek(end))
                    return false;
                batch = false;
                good = end;
            } else if (kind == M9Event::Begin) {
                batch = true;
                batchStart = before;
                batchBody = file.position();
                batchId = frame.sequence;
                entries = 0;
            } else if (kind == M9Event::Segment || kind == M9Event::Commit) {
                damaged[segment] = true;
                good = before;
                break;
            } else {
                apply(frame, text, segment, own);
                good = file.position();
            }
        }
        if (batch) {
            damaged[segment] = true;
            good = batchStart;
        }
        ends[segment] = good;
        return true;
    }
    struct Writer {
        File &file;
        size_t size = 0;
        uint32_t hash = 2166136261U;
        bool ok = true;
        void bytes(const void *data, size_t count)
        {
            if (!ok)
                return;
            const auto *p = static_cast<const uint8_t *>(data);
            ok = file.write(p, count) == count;
            if (ok) {
                hash = m9Hash(p, count, hash);
                size += count;
            }
        }
        void frame(M9Frame value, const char *text)
        {
            value.checksum = m9Checksum(value, text);
            bytes(&value, sizeof(value));
            bytes(text, value.length);
        }
    };

    template <class Tail> bool rewrite(unsigned segment, size_t prefix, Tail tail, size_t &result)
    {
        if (!powerHAL_isPowerLevelSafe())
            return false;
        const std::string temporary = paths[segment] + ".stage";
        bool ok = true;
        size_t written = 0;
        uint32_t expected = 0, actual = 2166136261U;
        {
            concurrency::LockGuard guard(spiLock);
            FSCom.remove(temporary.c_str());
            auto output = FSCom.open(temporary.c_str(), FILE_O_WRITE);
            auto input = prefix ? FSCom.open(paths[segment].c_str(), FILE_O_READ) : File();
            if (!output || (prefix && !input))
                ok = false;
            Writer writer{output};
            uint8_t buffer[256];
            size_t copied = 0;
            while (ok && copied < prefix) {
                const size_t count = std::min(sizeof(buffer), prefix - copied);
                ok = input.read(buffer, count) == count;
                if (ok)
                    writer.bytes(buffer, count);
                ok = ok && writer.ok;
                copied += count;
            }
            input.close();
            if (ok)
                tail(writer);
            ok = ok && writer.ok && writer.size <= M9_HISTORY_SEGMENT_SIZE;
            written = writer.size;
            expected = writer.hash;
            if (output)
                output.flush();
            output.close();
            auto check = FSCom.open(temporary.c_str(), FILE_O_READ);
            ok = ok && check && check.size() == written;
            size_t checked = 0;
            while (ok && checked < written) {
                const size_t count = std::min(sizeof(buffer), written - checked);
                ok = check.read(buffer, count) == count;
                if (ok)
                    actual = m9Hash(buffer, count, actual);
                checked += count;
            }
            check.close();
        }
        if (!ok || actual != expected || !renameFile(temporary.c_str(), paths[segment].c_str()))
            return false;
        result = written;
        return true;
    }

    bool bootstrap()
    {
        if (initialized)
            return true;
        if (present[0] || present[1])
            return false;
        size_t total = sizeof(M9Frame);
        for (size_t i = 0; i < used; ++i)
            total += sizeof(M9Frame) + at(i).frame.length;
        if (total > M9_HISTORY_SEGMENT_SIZE)
            return false;
        size_t result = 0;
        const bool ok = rewrite(
            0, 0,
            [&](Writer &writer) {
                M9Frame header{};
                header.kind = uint8_t(M9Event::Segment);
                header.timestamp = 1;
                writer.frame(header, "");
                for (size_t i = 0; i < used; ++i)
                    writer.frame(at(i).frame, at(i).text);
            },
            result);
        if (!ok) {
            fault = true;
            return false;
        }
        active = 0;
        generations[0] = 1;
        ends[0] = result;
        present[0] = true;
        initialized = true;
        for (size_t i = 0; i < used; ++i) {
            at(i).segment = 0;
            at(i).pending = false;
        }
        fault = false;
        return true;
    }
#endif

  public:
    ~M9History() { free(rows); }
    enum class Load { Ready, Missing, Failed };
    Load load(const std::string &filename, uint32_t own)
    {
        if (!allocate())
            return Load::Failed;
        first = used = 0;
        next = 1;
        initialized = fault = lost = corrupt = false;
        paths[0] = filename + ".m9a";
        paths[1] = filename + ".m9b";
#if ENABLE_MESSAGE_PERSISTENCE && defined(FSCom)
        for (unsigned i = 0; i < 2; ++i) {
            present[i] = damaged[i] = false;
            generations[i] = 0;
            ends[i] = 0;
            concurrency::LockGuard guard(spiLock);
            if (!FSCom.exists(paths[i].c_str()))
                continue;
            present[i] = true;
            auto file = FSCom.open(paths[i].c_str(), FILE_O_READ);
            M9Frame header{};
            char empty[MAX_MESSAGE_SIZE];
            const bool valid = file && file.size() <= M9_HISTORY_SEGMENT_SIZE && readFrame(file, header, empty) &&
                               header.kind == uint8_t(M9Event::Segment) && header.timestamp != 0;
            file.close();
            if (!valid) {
                fault = corrupt = true;
                return Load::Failed;
            }
            generations[i] = header.timestamp;
        }
        if (!present[0] && !present[1])
            return Load::Missing;
        if (present[0] && present[1] && generations[0] == generations[1]) {
            fault = corrupt = true;
            return Load::Failed;
        }
        const unsigned old = !present[0] ? 1 : !present[1] ? 0 : generations[0] < generations[1] ? 0 : 1;
        active = present[old ^ 1U] ? old ^ 1U : old;
        if (!replaySegment(old, own) || (active != old && !replaySegment(active, own))) {
            fault = corrupt = true;
            return Load::Failed;
        }
        initialized = true;
        fault = damaged[0] || damaged[1];
        return Load::Ready;
#else
        (void)own;
        return Load::Failed;
#endif
    }
    bool contains(const M9ImportedMessage &candidate) const
    {
        if (!rows)
            return false;
        for (size_t i = 0; i < used; ++i) {
            const auto &row = at(i);
            const auto &frame = row.frame;
            const bool bothBroadcast =
                (frame.dest == 0 || frame.dest == UINT32_MAX) && (candidate.dest == 0 || candidate.dest == UINT32_MAX);
            if (frame.timestamp == candidate.timestamp && frame.sender == candidate.sender &&
                (frame.dest == candidate.dest || bothBroadcast) && frame.channel == candidate.channel &&
                frame.length == candidate.text.size() && !std::memcmp(row.text, candidate.text.data(), frame.length))
                return true;
        }
        return false;
    }
    uint32_t oldest(unsigned scope, uint32_t id, uint32_t own) const
    {
        for (size_t i = 0; i < used; ++i) {
            const auto &frame = at(i).frame;
            const bool broadcast = frame.dest == 0 || frame.dest == UINT32_MAX;
            if (!scope || (scope == 1 && broadcast && frame.channel == id) ||
                (scope == 2 && !broadcast && m9Conversation(frame, own) == id))
                return frame.sequence;
        }
        return 0;
    }
    bool import(const std::vector<const M9ImportedMessage *> &selected, uint32_t own)
    {
#if ENABLE_MESSAGE_PERSISTENCE && defined(FSCom)
        if (selected.empty())
            return true;
        if (!initialized && !bootstrap())
            return false;
        for (unsigned i = 0; i < 2; ++i)
            if (damaged[i] && !repair(i))
                return false;
        size_t size = 0;
        for (const auto *entry : selected)
            size += sizeof(M9Frame) + entry->text.size();
        if (size > M9_HISTORY_SEGMENT_SIZE - sizeof(M9Frame))
            return false;
        const bool rotating = ends[active] + size > M9_HISTORY_SEGMENT_SIZE;
        const unsigned target = rotating ? active ^ 1U : active;
        const uint32_t generation = rotating ? generations[active] + 1 : generations[active];
        if (!generation)
            return false;
        uint32_t serial = next;
        auto make = [&](const M9ImportedMessage &entry) {
            M9Frame frame{};
            frame.kind = uint8_t(M9Event::Message);
            frame.sequence = serial++;
            if (!serial)
                serial = 1;
            frame.timestamp = entry.timestamp;
            frame.sender = entry.sender;
            frame.dest = entry.dest;
            frame.channel = entry.channel;
            frame.length = entry.text.size();
            frame.flags = M9_IMPORT;
            frame.status = uint8_t(entry.sender != own ? AckStatus::ACKED
                                   : entry.status == 2 ? AckStatus::RELAYED
                                   : entry.status == 3 ? AckStatus::TIMEOUT
                                   : entry.status == 4 ? AckStatus::ACKED
                                   : entry.status == 5 ? AckStatus::NACKED
                                                       : AckStatus::NONE);
            return frame;
        };
        size_t written = 0;
        if (!rewrite(
                target, rotating ? 0 : ends[active],
                [&](Writer &writer) {
                    if (rotating) {
                        M9Frame header{};
                        header.kind = uint8_t(M9Event::Segment);
                        header.timestamp = generation;
                        writer.frame(header, "");
                    }
                    for (auto it = selected.rbegin(); it != selected.rend(); ++it) {
                        auto frame = make(**it);
                        writer.frame(frame, (*it)->text.data());
                    }
                },
                written)) {
            fault = true;
            return false;
        }
        if (rotating) {
            erase([&](const M9Row &row) { return !row.pending && row.segment == target; });
            active = target;
            generations[target] = generation;
            present[target] = true;
            damaged[target] = false;
        }
        ends[active] = written;
        serial = next;
        for (auto it = selected.rbegin(); it != selected.rend(); ++it) {
            const auto frame = make(**it);
            add(frame, (*it)->text.data(), active, false, true);
        }
        next = serial;
        fault = false;
        return true;
#else
        (void)selected;
        (void)own;
        return false;
#endif
    }
    bool allocate()
    {
        if (!rows) {
            rows =
                static_cast<M9Row *>(heap_caps_calloc(M9_HISTORY_CAPACITY, sizeof(M9Row), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (rows)
                for (size_t i = 0; i < M9_HISTORY_CAPACITY; ++i)
                    new (&rows[i]) M9Row{};
        }
        return rows != nullptr;
    }
    size_t size() const { return used; }
    const M9Row &entry(size_t index) const { return at(index); }
    bool ready() const { return rows != nullptr && !corrupt; }
    bool corrupted() const { return corrupt; }
    void setCorrupt() { corrupt = true; }
    void invalidate()
    {
        first = used = 0;
        initialized = false;
        corrupt = true;
    }
    bool durable() const
    {
        if (!initialized || fault || lost || damaged[0] || damaged[1])
            return false;
        for (size_t i = 0; i < used; ++i)
            if (at(i).pending || at(i).statusPending || at(i).timePending)
                return false;
        return true;
    }
    bool hasPending() const
    {
        for (size_t i = 0; i < used; ++i)
            if (at(i).pending || at(i).statusPending || at(i).timePending)
                return true;
        return false;
    }
    uint32_t nextSequence()
    {
        const uint32_t value = next++;
        if (!next)
            next = 1;
        return value;
    }
    void remember(const StoredMessage &message, const char *text, bool currentBoot = true)
    {
        if (!rows)
            return;
        M9Frame frame{};
        frame.kind = uint8_t(M9Event::Message);
        frame.sequence = nextSequence();
        frame.timestamp = message.timestamp;
        frame.sender = message.sender;
        frame.dest = message.dest;
        frame.packetId = message.packetId;
        frame.channel = message.channelIndex;
        frame.status = uint8_t(message.ackStatus);
        frame.flags = (message.isBootRelative ? M9_BOOT_RELATIVE : 0) | (message.xeddsaSigned ? M9_SIGNED : 0);
        frame.length = std::min<size_t>(message.textLength, MAX_MESSAGE_SIZE - 1);
        add(frame, text, 255, true, false, currentBoot);
    }
    bool upgrade(uint32_t now, uint32_t uptime)
    {
        if (!now || now < uptime)
            return false;
        bool changed = false;
        for (size_t i = 0; i < used; ++i) {
            auto &row = at(i);
            if (!row.currentBoot || !(row.frame.flags & M9_BOOT_RELATIVE) || !row.frame.timestamp || row.frame.timestamp > uptime)
                continue;
            row.frame.timestamp += now - uptime;
            row.frame.flags &= ~M9_BOOT_RELATIVE;
            row.currentBoot = false;
            row.timePending = !row.pending;
            changed = true;
        }
        return changed;
    }
    bool flushOne()
    {
#if ENABLE_MESSAGE_PERSISTENCE && defined(FSCom)
        if (!initialized && !bootstrap())
            return false;
        for (unsigned i = 0; i < 2; ++i)
            if (damaged[i] && !repair(i))
                return false;
        fault = false;
        for (size_t i = 0; i < used; ++i) {
            const auto &row = at(i);
            if (!row.pending && !row.statusPending && !row.timePending)
                continue;
            const bool newMessage = row.pending;
            const bool status = !newMessage && row.statusPending;
            M9Frame frame = row.frame;
            if (!row.pending) {
                frame.kind = uint8_t(status ? M9Event::Ack : M9Event::Timestamp);
                frame.length = 0;
            }
            char text[MAX_MESSAGE_SIZE];
            if (frame.length)
                std::memcpy(text, row.text, frame.length);
            text[frame.length] = '\0';
            if (!append(frame, text))
                return false;
            for (size_t j = 0; j < used; ++j)
                if (at(j).frame.sequence == frame.sequence) {
                    if (newMessage)
                        at(j).segment = active;
                    at(j).pending = false;
                    if (newMessage || status)
                        at(j).statusPending = false;
                    if (newMessage || !status)
                        at(j).timePending = false;
                    break;
                }
            return true;
        }
        return true;
#else
        return false;
#endif
    }
    bool operation(M9Event kind, uint32_t value, uint32_t own)
    {
#if ENABLE_MESSAGE_PERSISTENCE && defined(FSCom)
        if (!initialized && !bootstrap())
            return false;
        M9Frame frame{};
        frame.kind = uint8_t(kind);
        frame.dest = value;
        if (kind == M9Event::DeleteOne)
            frame.sequence = value;
        if (!append(frame, ""))
            return false;
        apply(frame, "", active, own);
        return true;
#else
        (void)kind;
        (void)value;
        (void)own;
        return false;
#endif
    }
    bool acknowledge(uint32_t packet, uint32_t from, bool failed, uint32_t own)
    {
        for (size_t i = used; i; --i) {
            auto &row = at(i - 1);
            if (!packet || row.frame.packetId != packet || row.frame.sender != own ||
                row.frame.status == uint8_t(AckStatus::ACKED))
                continue;
            const auto status = failed                                                     ? AckStatus::NACKED
                                : (row.frame.dest == from || row.frame.dest == UINT32_MAX) ? AckStatus::ACKED
                                                                                           : AckStatus::RELAYED;
            row.frame.status = uint8_t(status);
            row.statusPending = !row.pending;
            return true;
        }
        return false;
    }
};

M9History g_m9History;

bool m9ClearMarkerExists(const std::string &filename)
{
#ifdef FSCom
    concurrency::LockGuard guard(spiLock);
    return FSCom.exists((filename + ".m9clear").c_str());
#else
    (void)filename;
    return false;
#endif
}

bool m9CommitClear(const std::string &filename)
{
#ifdef FSCom
    if (m9ClearMarkerExists(filename))
        return true;
    if (!powerHAL_isPowerLevelSafe())
        return false;
    const std::string marker = filename + ".m9clear";
    const std::string temporary = marker + ".stage";
    constexpr uint32_t magic = 0x4d39434c;
    bool ok;
    {
        concurrency::LockGuard guard(spiLock);
        FSCom.remove(temporary.c_str());
        auto file = FSCom.open(temporary.c_str(), FILE_O_WRITE);
        ok = file && file.write(reinterpret_cast<const uint8_t *>(&magic), sizeof(magic)) == sizeof(magic);
        if (file)
            file.flush();
        file.close();
        auto verify = FSCom.open(temporary.c_str(), FILE_O_READ);
        uint32_t read = 0;
        ok = ok && verify && verify.size() == sizeof(read) &&
             verify.read(reinterpret_cast<uint8_t *>(&read), sizeof(read)) == sizeof(read) && read == magic;
        verify.close();
    }
    return ok && renameFile(temporary.c_str(), marker.c_str());
#else
    (void)filename;
    return false;
#endif
}

bool m9FinishClear(const std::string &filename)
{
#ifdef FSCom
    if (!powerHAL_isPowerLevelSafe())
        return false;
    static constexpr const char *suffixes[] = {"",           ".tmp",        ".m9a",        ".m9b",          ".m9a.stage",
                                               ".m9b.stage", ".m9a.repair", ".m9b.repair", ".m9clear.stage"};
    concurrency::LockGuard guard(spiLock);
    for (const auto *suffix : suffixes) {
        const auto path = filename + suffix;
        if (FSCom.exists(path.c_str()) && !FSCom.remove(path.c_str()))
            return false;
    }
    const auto marker = filename + ".m9clear";
    return !FSCom.exists(marker.c_str()) || FSCom.remove(marker.c_str());
#else
    (void)filename;
    return false;
#endif
}
} // namespace
#endif

// Reset pool (called on boot or clear)
static inline void resetMessagePool()
{
    if (!g_messagePool) {
        g_messagePool = static_cast<char *>(malloc(MESSAGE_TEXT_POOL_SIZE));
        if (!g_messagePool) {
            LOG_ERROR("MessageStore: Failed to allocate %d bytes for message pool", MESSAGE_TEXT_POOL_SIZE);
            memaudit::set("msgstore", 0);
            return;
        }
        memaudit::set("msgstore", MESSAGE_TEXT_POOL_SIZE);
    }
    g_poolWritePos = 0;
#ifdef M9_SLINT
    std::fill(g_m9TextSlots, g_m9TextSlots + M9_TEXT_SLOTS, false);
#endif
    memset(g_messagePool, 0, MESSAGE_TEXT_POOL_SIZE);
}

// Allocate text in pool and return offset
// If not enough space remains, wrap around (ring buffer style)
static inline uint16_t storeTextInPool(const char *src, size_t len)
{
    // Pool allocation can fail at boot; getTextFromPool() already maps offset 0 to "" in that case
    if (!g_messagePool) {
#ifdef M9_SLINT
        return UINT16_MAX;
#else
        return 0;
#endif
    }

    if (len >= MAX_MESSAGE_SIZE)
        len = MAX_MESSAGE_SIZE - 1;

#ifdef M9_SLINT
    const size_t start = (g_poolWritePos / MAX_MESSAGE_SIZE) % M9_TEXT_SLOTS;
    size_t chosen = M9_TEXT_SLOTS;
    for (size_t i = 0; i < M9_TEXT_SLOTS; ++i) {
        const auto candidate = (start + i) % M9_TEXT_SLOTS;
        if (!g_m9TextSlots[candidate]) {
            chosen = candidate;
            break;
        }
    }
    if (chosen == M9_TEXT_SLOTS) {
        for (size_t i = 0; i < M9_TEXT_SLOTS; ++i) {
            const auto candidate = (start + i) % M9_TEXT_SLOTS;
            const auto offset = candidate * MAX_MESSAGE_SIZE;
            bool live = false;
            for (const auto &message : messageStore.getLiveMessages())
                live |= message.textOffset == offset;
            if (!live) {
                chosen = candidate;
                break;
            }
        }
    }
    if (chosen == M9_TEXT_SLOTS)
        return UINT16_MAX;
    const uint16_t offset = chosen * MAX_MESSAGE_SIZE;
    g_m9TextSlots[chosen] = true;
    g_poolWritePos = ((chosen + 1) % M9_TEXT_SLOTS) * MAX_MESSAGE_SIZE;
    std::memmove(&g_messagePool[offset], src, len);
    g_messagePool[offset + len] = '\0';
    return offset;
#else
    // Wrap pool if out of space
    if (g_poolWritePos + len + 1 >= MESSAGE_TEXT_POOL_SIZE) {
        g_poolWritePos = 0;
    }

    uint16_t offset = g_poolWritePos;
    memcpy(&g_messagePool[g_poolWritePos], src, len);
    g_messagePool[g_poolWritePos + len] = '\0';
    g_poolWritePos += (len + 1);
    return offset;
#endif
}

// Retrieve a const pointer to message text by offset
static inline const char *getTextFromPool(uint16_t offset)
{
    if (!g_messagePool || offset >= MESSAGE_TEXT_POOL_SIZE)
        return "";
    return &g_messagePool[offset];
}

#ifdef M9_SLINT
static StoredMessage m9StoredMessage(const M9Frame &frame)
{
    StoredMessage message;
    message.packetId = frame.packetId;
    message.timestamp = frame.timestamp;
    message.sender = frame.sender;
    message.dest = frame.dest;
    message.channelIndex = frame.channel;
    message.type = frame.dest == 0 || frame.dest == UINT32_MAX ? MessageType::BROADCAST : MessageType::DM_TO_US;
    message.isBootRelative = frame.flags & M9_BOOT_RELATIVE;
    message.ackStatus = static_cast<AckStatus>(frame.status);
    message.xeddsaSigned = frame.flags & M9_SIGNED;
    message.textLength = frame.length;
    return message;
}

static void m9RebuildLive(std::deque<StoredMessage> &messages)
{
    messages.clear();
    resetMessagePool();
    const size_t count = g_m9History.size();
    const size_t start = count > MAX_MESSAGES_SAVED ? count - MAX_MESSAGES_SAVED : 0;
    for (size_t i = start; i < count; ++i) {
        const auto &row = g_m9History.entry(i);
        auto message = m9StoredMessage(row.frame);
        message.textOffset = storeTextInPool(row.text, message.textLength);
        if (message.textOffset == UINT16_MAX)
            break;
        messages.push_back(message);
    }
}
#endif

static inline bool isIgnoredNodeNum(uint32_t nodeNum)
{
    if (nodeNum == 0 || nodeNum == NODENUM_BROADCAST)
        return false;

    const meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(nodeNum);
    return nodeInfoLiteIsIgnored(node);
}

// Helper: assign a timestamp (RTC if available, else boot-relative)
static inline void assignTimestamp(StoredMessage &sm)
{
    uint32_t nowSecs = getValidTime(RTCQuality::RTCQualityDevice, true);
    if (nowSecs) {
        sm.timestamp = nowSecs;
        sm.isBootRelative = false;
    } else {
        // Uptime seconds, not millis()/1000: a stamp taken before the 32-bit wrap otherwise reads as
        // newer than "now" afterwards, and upgradeBootRelativeTimestamps() then declines to heal it.
        sm.timestamp = Time::getUptimeSecs();
        sm.isBootRelative = true;
    }
}

// Generic push with cap (used by live + persisted queues)
template <typename T> static inline void pushWithLimit(std::deque<T> &queue, const T &msg)
{
    if (queue.size() >= MAX_MESSAGES_SAVED) {
#ifdef M9_SLINT
        const auto offset = queue.front().textOffset;
#endif
        queue.pop_front();
        queue.push_back(msg);
#ifdef M9_SLINT
        releaseM9TextSlot(queue, offset);
#endif
    } else
        queue.push_back(msg);
}

template <typename T> static inline void pushWithLimit(std::deque<T> &queue, T &&msg)
{
    if (queue.size() >= MAX_MESSAGES_SAVED) {
#ifdef M9_SLINT
        const auto offset = queue.front().textOffset;
#endif
        queue.pop_front();
        queue.emplace_back(std::move(msg));
#ifdef M9_SLINT
        releaseM9TextSlot(queue, offset);
#endif
    } else
        queue.emplace_back(std::move(msg));
}

MessageStore::MessageStore(const std::string &label)
{
    filename = "/Messages_" + label + ".msgs";
    resetMessagePool(); // initialize text pool on boot
}

// Live message handling (RAM only)
void MessageStore::addLiveMessage(StoredMessage &&msg)
{
#ifdef M9_SLINT
    if (msg.textOffset == UINT16_MAX)
        return;
    if (!(msg.textOffset % MAX_MESSAGE_SIZE) && msg.textOffset < M9_TEXT_SLOTS * MAX_MESSAGE_SIZE)
        g_m9TextSlots[msg.textOffset / MAX_MESSAGE_SIZE] = true;
#endif
    pushWithLimit(liveMessages, std::move(msg));
#ifdef M9_SLINT
    if (g_m9History.ready() && !liveMessages.empty())
        g_m9History.remember(liveMessages.back(), getTextFromPool(liveMessages.back().textOffset));
#endif
    changed();
}
void MessageStore::addLiveMessage(const StoredMessage &msg)
{
#ifdef M9_SLINT
    if (msg.textOffset == UINT16_MAX)
        return;
    if (!(msg.textOffset % MAX_MESSAGE_SIZE) && msg.textOffset < M9_TEXT_SLOTS * MAX_MESSAGE_SIZE)
        g_m9TextSlots[msg.textOffset / MAX_MESSAGE_SIZE] = true;
#endif
    pushWithLimit(liveMessages, msg);
#ifdef M9_SLINT
    if (g_m9History.ready() && !liveMessages.empty())
        g_m9History.remember(liveMessages.back(), getTextFromPool(liveMessages.back().textOffset));
#endif
    changed();
}

#if ENABLE_MESSAGE_PERSISTENCE
static bool g_messageStoreHasUnsavedChanges = false;
static uint32_t g_lastAutoSaveMs = 0; // last time we actually saved

static inline uint32_t autosaveIntervalMs()
{
    uint32_t sec = (uint32_t)MESSAGE_AUTOSAVE_INTERVAL_SEC;
    if (sec < 60)
        sec = 60;
    return sec * 1000UL;
}

// Mark new messages in RAM that need to be saved later
static inline void markMessageStoreUnsaved()
{
    g_messageStoreHasUnsavedChanges = true;

    if (g_lastAutoSaveMs == 0) {
        g_lastAutoSaveMs = Time::getMillis();
    }
}

// Called periodically from the main loop in main.cpp
static inline void autosaveTick(MessageStore *store)
{
    if (!store)
        return;

    uint32_t now = Time::getMillis();

    if (g_lastAutoSaveMs == 0) {
        g_lastAutoSaveMs = now;
        return;
    }

    if (Throttle::isWithinTimespanMs(g_lastAutoSaveMs, autosaveIntervalMs()))
        return;

    // Autosave interval reached, only save if there are unsaved messages.
    if (g_messageStoreHasUnsavedChanges) {
        LOG_INFO("Autosaving MessageStore to flash");
        store->saveToFlash();
    } else {
        LOG_INFO("Autosave skipped, no changes to save");
        g_lastAutoSaveMs = now;
    }
}
#endif

bool MessageStore::shouldStorePacket(const meshtastic_MeshPacket &packet) const
{
    const uint32_t localNode = nodeDB->getNodeNum();
    const bool isDM = packet.to != 0 && packet.to != NODENUM_BROADCAST;
    if (isDM) {
        const bool outgoing = packet.from == 0 || packet.from == localNode;
        const uint32_t peer = outgoing ? packet.to : packet.from;
        return !isIgnoredNodeNum(peer);
    }

    if (packet.from != 0 && packet.from != localNode)
        return !isIgnoredNodeNum(packet.from);

    return true;
}

bool MessageStore::isMessageVisible(const StoredMessage &msg) const
{
    const uint32_t localNode = nodeDB->getNodeNum();
    if (msg.type == MessageType::DM_TO_US) {
        const uint32_t peer = (msg.sender == localNode) ? msg.dest : msg.sender;
        return !isIgnoredNodeNum(peer);
    }

    if (msg.sender != 0 && msg.sender != localNode)
        return !isIgnoredNodeNum(msg.sender);

    return true;
}

#ifdef M9_SLINT
void MessageStore::applyM9Ack(uint32_t id, uint32_t from, bool failed)
{
    if (g_m9History.ready() && g_m9History.acknowledge(id, from, failed, nodeDB->getNodeNum()))
        changed();
    for (auto &msg : liveMessages) {
        if (id && msg.packetId == id && msg.sender == nodeDB->getNodeNum() && msg.ackStatus != AckStatus::ACKED) {
            changed();
            msg.ackStatus = failed                                                ? AckStatus::NACKED
                            : (msg.dest == from || msg.dest == NODENUM_BROADCAST) ? AckStatus::ACKED
                                                                                  : AckStatus::RELAYED;
#if ENABLE_MESSAGE_PERSISTENCE
            markMessageStoreUnsaved();
#endif
            return;
        }
    }
}

bool MessageStore::containsM9Message(const M9ImportedMessage &candidate) const
{
    if (g_m9History.ready())
        return g_m9History.contains(candidate);
    if (!g_messagePool)
        return false;
    for (const auto &message : liveMessages) {
        const bool broadcast =
            (message.dest == 0 || message.dest == UINT32_MAX) && (candidate.dest == 0 || candidate.dest == UINT32_MAX);
        if (message.timestamp == candidate.timestamp && message.sender == candidate.sender &&
            (message.dest == candidate.dest || broadcast) && message.channelIndex == candidate.channel &&
            message.textLength == candidate.text.size() && message.textOffset < MESSAGE_TEXT_POOL_SIZE &&
            candidate.text.size() < MESSAGE_TEXT_POOL_SIZE - message.textOffset &&
            !std::memcmp(g_messagePool + message.textOffset, candidate.text.data(), candidate.text.size()) &&
            g_messagePool[message.textOffset + candidate.text.size()] == '\0')
            return true;
    }
    return false;
}

bool MessageStore::m9HistoryReady() const
{
    return g_m9History.ready();
}
bool MessageStore::retryM9History()
{
    // Reload clears the live pool. Never drop messages received while storage was offline.
    if (!g_m9History.ready() && liveMessages.empty())
        loadFromFlash();
    return g_m9History.ready() && (g_m9History.durable() || g_m9History.flushOne());
}
bool MessageStore::m9HistoryDurable() const
{
    return g_m9History.durable();
}

void MessageStore::visitM9Chats(void *context, void (*visit)(void *, const M9ChatSummary &)) const
{
    if (!visit || !nodeDB)
        return;
    constexpr size_t tableSize = 512;
    static_assert(tableSize > M9_HISTORY_CAPACITY && (tableSize & (tableSize - 1)) == 0);
    std::array<uint32_t, tableSize> seen{};
    std::array<bool, tableSize> occupied{};
    const uint32_t own = nodeDB->getNodeNum();
    auto emit = [&](const StoredMessage &message, const char *text, size_t length) {
        const uint32_t id = message.type == MessageType::BROADCAST ? message.channelIndex
                            : message.sender == own                ? message.dest
                                                                   : message.sender;
        size_t slot = (id * 2654435761U) >> 23;
        while (occupied[slot] && seen[slot] != id)
            slot = (slot + 1) & (tableSize - 1);
        if (occupied[slot] || !isMessageVisible(message))
            return;
        seen[slot] = id;
        occupied[slot] = true;
        M9ChatSummary summary{};
        summary.id = id;
        summary.timestamp = message.timestamp;
        summary.isBootRelative = message.isBootRelative;
        size_t n = std::min(length, sizeof(summary.snippet) - 1);
        if (n < length)
            while (n && (uint8_t(text[n]) & 0xc0) == 0x80)
                --n;
        for (size_t i = 0; i < n; ++i)
            summary.snippet[i] = text[i] == '\n' || text[i] == '\r' ? ' ' : text[i];
        summary.snippet[n] = '\0';
        visit(context, summary);
    };
    if (g_m9History.ready()) {
        for (size_t i = g_m9History.size(); i; --i) {
            const auto &row = g_m9History.entry(i - 1);
            const auto message = m9StoredMessage(row.frame);
            emit(message, row.text, row.frame.length);
        }
    } else {
        for (auto it = liveMessages.rbegin(); it != liveMessages.rend(); ++it)
            emit(*it, getTextFromPool(it->textOffset), it->textLength);
    }
}

void MessageStore::visitM9History(uint32_t id, void *context, void (*visit)(void *, const M9HistoryEntry &)) const
{
    if (!visit || !nodeDB)
        return;
    const uint32_t own = nodeDB->getNodeNum();
    auto belongs = [&](const StoredMessage &message) {
        const uint32_t chat = message.type == MessageType::BROADCAST ? message.channelIndex
                              : message.sender == own                ? message.dest
                                                                     : message.sender;
        return chat == id && isMessageVisible(message);
    };
    auto emit = [&](const StoredMessage &message, const char *text) {
        const M9HistoryEntry entry{message.timestamp,      message.sender,       message.dest,
                                   message.packetId,       message.channelIndex, message.ackStatus,
                                   message.isBootRelative, message.xeddsaSigned, text,
                                   message.textLength};
        visit(context, entry);
    };
    if (g_m9History.ready()) {
        size_t start = g_m9History.size(), matched = 0;
        while (start && matched < M9_HISTORY_PER_CHAT) {
            --start;
            if (belongs(m9StoredMessage(g_m9History.entry(start).frame)))
                ++matched;
        }
        for (size_t i = start; i < g_m9History.size(); ++i) {
            const auto &row = g_m9History.entry(i);
            const auto message = m9StoredMessage(row.frame);
            if (belongs(message))
                emit(message, row.text);
        }
    } else {
        for (const auto &message : liveMessages)
            if (belongs(message))
                emit(message, getTextFromPool(message.textOffset));
    }
}
#endif

// Add from incoming/outgoing packet
const StoredMessage *MessageStore::tryAddFromPacket(const meshtastic_MeshPacket &packet)
{
    if (!shouldStorePacket(packet)) {
        LOG_DEBUG("Drop store 0x%08x", packet.from);
        return nullptr;
    }

    StoredMessage sm;
    assignTimestamp(sm);
    sm.channelIndex = packet.channel;
#ifdef M9_SLINT
    sm.packetId = packet.id;
#endif

    const char *payload = reinterpret_cast<const char *>(packet.decoded.payload.bytes);
    // payload.bytes is not NUL-terminated, so bound by the received size too: a shorter message
    // stored after a longer one would otherwise pick up the previous occupant's trailing bytes.
    size_t avail = packet.decoded.payload.size;
    if (avail > MAX_MESSAGE_SIZE - 1)
        avail = MAX_MESSAGE_SIZE - 1;
    size_t len = strnlen(payload, avail);
    sm.textOffset = storeTextInPool(payload, len);
#ifdef M9_SLINT
    if (sm.textOffset == UINT16_MAX)
        return nullptr;
#endif
    sm.textLength = len;

    // Determine sender
    uint32_t localNode = nodeDB->getNodeNum();
    sm.sender = (packet.from == 0) ? localNode : packet.from;

    sm.dest = packet.to;

    bool isDM = (sm.dest != 0 && sm.dest != NODENUM_BROADCAST);

    sm.type = isDM ? MessageType::DM_TO_US : MessageType::BROADCAST;
    sm.ackStatus = (packet.from == 0) ? AckStatus::NONE : AckStatus::ACKED;

#if !(MESHTASTIC_EXCLUDE_PKI_KEYGEN || MESHTASTIC_EXCLUDE_PKI)
    sm.xeddsaSigned = packet.xeddsa_signed;
#endif

    addLiveMessage(sm);

#if ENABLE_MESSAGE_PERSISTENCE
    markMessageStoreUnsaved();
#endif

    return &liveMessages.back();
}

#if ENABLE_MESSAGE_PERSISTENCE

// Compact, fixed-size on-flash representation using offset + length
struct __attribute__((packed)) StoredMessageRecord {
    uint32_t timestamp;
    uint32_t sender;
    uint8_t channelIndex;
    uint32_t dest;
    uint8_t isBootRelative;
    uint8_t ackStatus;           // static_cast<uint8_t>(AckStatus)
    uint8_t type;                // static_cast<uint8_t>(MessageType)
    uint8_t xeddsaSigned;        // 1 if packet carried a verified XEdDSA signature
    uint16_t textLength;         // message length
    char text[MAX_MESSAGE_SIZE]; // store actual text here
};

#ifdef M9_SLINT
struct __attribute__((packed)) M9LegacyMessageRecord {
    uint32_t timestamp;
    uint32_t sender;
    uint8_t channelIndex;
    uint32_t dest;
    uint8_t isBootRelative;
    uint8_t ackStatus;
    uint8_t type;
    uint8_t xeddsaSigned;
    uint16_t textLength;
    char text[220];
};

static inline bool readM9LegacyMessageRecord(File &f, StoredMessage &m)
{
    M9LegacyMessageRecord rec{};
    if (f.readBytes(reinterpret_cast<char *>(&rec), sizeof(rec)) != sizeof(rec))
        return false;
    m.timestamp = rec.timestamp;
    m.sender = rec.sender;
    m.channelIndex = rec.channelIndex;
    m.dest = rec.dest;
    m.isBootRelative = rec.isBootRelative;
    m.ackStatus = static_cast<AckStatus>(rec.ackStatus);
    m.type = static_cast<MessageType>(rec.type);
    m.xeddsaSigned = rec.xeddsaSigned != 0;
    m.textLength = strnlen(rec.text, sizeof(rec.text));
    m.textOffset = storeTextInPool(rec.text, m.textLength);
    return m.textOffset != UINT16_MAX;
}
#endif

// Serialize one StoredMessage to flash
static inline bool writeMessageRecord(SafeFile &f, const StoredMessage &m)
{
    StoredMessageRecord rec = {};
    rec.timestamp = m.timestamp;
    rec.sender = m.sender;
    rec.channelIndex = m.channelIndex;
    rec.dest = m.dest;
    rec.isBootRelative = m.isBootRelative;
    rec.ackStatus = static_cast<uint8_t>(m.ackStatus);
    rec.type = static_cast<uint8_t>(m.type);
    rec.xeddsaSigned = m.xeddsaSigned ? 1 : 0;
    rec.textLength = m.textLength;

    // Copy the actual text into the record from RAM pool
    const char *txt = getTextFromPool(m.textOffset);
    strncpy(rec.text, txt, MAX_MESSAGE_SIZE - 1);
    rec.text[MAX_MESSAGE_SIZE - 1] = '\0';

    return f.write(reinterpret_cast<const uint8_t *>(&rec), sizeof(rec)) == sizeof(rec);
}

// Deserialize one StoredMessage from flash; returns false on short read
static inline bool readMessageRecord(File &f, StoredMessage &m)
{
    StoredMessageRecord rec = {};
    if (f.readBytes(reinterpret_cast<char *>(&rec), sizeof(rec)) != sizeof(rec))
        return false;

    m.timestamp = rec.timestamp;
    m.sender = rec.sender;
    m.channelIndex = rec.channelIndex;
    m.dest = rec.dest;
    m.isBootRelative = rec.isBootRelative;
    m.ackStatus = static_cast<AckStatus>(rec.ackStatus);
    m.type = static_cast<MessageType>(rec.type);
    m.xeddsaSigned = rec.xeddsaSigned != 0;
    m.textLength = rec.textLength;

    // 💡 Re-store text into pool and update offset
    m.textLength = strnlen(rec.text, MAX_MESSAGE_SIZE - 1);
    m.textOffset = storeTextInPool(rec.text, m.textLength);
#ifdef M9_SLINT
    if (m.textOffset == UINT16_MAX)
        return false;
#endif

    return true;
}

#ifdef M9_SLINT
bool MessageStore::importM9Messages(const std::vector<M9ImportedMessage> &messages)
{
#ifdef FSCom
    if (g_m9History.ready()) {
        if (!nodeDB || messages.size() > M9_HISTORY_IMPORT_LIMIT)
            return false;
        const auto own = nodeDB->getNodeNum();
        const size_t free = M9_HISTORY_CAPACITY - g_m9History.size();
        std::vector<const M9ImportedMessage *> selected;
        selected.reserve(std::min(free, messages.size()));
        for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
            const auto &entry = *it;
            const bool direct = entry.dest != 0 && entry.dest != UINT32_MAX;
            if (!entry.sender || entry.sender == UINT32_MAX || entry.channel >= 8 || entry.status > 7 || entry.status == 6 ||
                entry.text.empty() || entry.text.size() >= MAX_MESSAGE_SIZE || entry.text.find('\0') != std::string::npos ||
                (direct && entry.sender != own && entry.dest != own))
                return false;
            if (g_m9History.contains(entry))
                continue;
            auto probe = StoredMessage{};
            probe.sender = entry.sender;
            probe.dest = entry.dest;
            probe.channelIndex = entry.channel;
            probe.type = direct ? MessageType::DM_TO_US : MessageType::BROADCAST;
            if (!isMessageVisible(probe))
                continue;
            bool duplicate = false;
            for (const auto *other : selected)
                duplicate |= entry.timestamp == other->timestamp && entry.sender == other->sender && entry.dest == other->dest &&
                             entry.channel == other->channel && entry.text == other->text;
            if (duplicate)
                continue;
            if (selected.size() == free) {
                if (!free)
                    return false;
                break;
            }
            selected.push_back(&entry);
        }
        if (selected.empty())
            return true;
        std::reverse(selected.begin(), selected.end());
        if (!g_m9History.import(selected, own))
            return false;
        m9RebuildLive(liveMessages);
        changed();
        return true;
    }
    if (!g_messagePool || !nodeDB || messages.size() > MAX_MESSAGES_SAVED)
        return false;
    const auto own = nodeDB->getNodeNum();
    std::vector<const M9ImportedMessage *> selected;
    const size_t free = MAX_MESSAGES_SAVED - std::min<size_t>(liveMessages.size(), MAX_MESSAGES_SAVED);
    for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
        const auto &entry = *it;
        const bool direct = entry.dest != 0 && entry.dest != UINT32_MAX;
        if (!entry.sender || entry.sender == UINT32_MAX || entry.channel >= 8 || entry.status > 7 || entry.status == 6 ||
            entry.text.empty() || entry.text.size() >= MAX_MESSAGE_SIZE || entry.text.find('\0') != std::string::npos ||
            (direct && entry.sender != own && entry.dest != own))
            return false;
        if (containsM9Message(entry))
            continue;
        StoredMessage probe;
        probe.sender = entry.sender;
        probe.dest = entry.dest;
        probe.channelIndex = entry.channel;
        probe.type = direct ? MessageType::DM_TO_US : MessageType::BROADCAST;
        if (!isMessageVisible(probe))
            continue;
        bool duplicate = false;
        for (const auto *other : selected)
            duplicate |= entry.timestamp == other->timestamp && entry.sender == other->sender && entry.dest == other->dest &&
                         entry.channel == other->channel && entry.text == other->text;
        if (duplicate)
            continue;
        if (selected.size() == free) {
            if (!free)
                return false;
            break;
        }
        selected.push_back(&entry);
    }
    if (selected.empty())
        return true;
    if (!powerHAL_isPowerLevelSafe())
        return false;
    std::reverse(selected.begin(), selected.end());

    struct Staged {
        StoredMessage message;
        std::string text;
    };
    std::vector<Staged> staged;
    staged.reserve(selected.size() + liveMessages.size());
    for (const auto *entry : selected) {
        StoredMessage message;
        message.timestamp = entry->timestamp;
        message.sender = entry->sender;
        message.dest = entry->dest;
        message.channelIndex = entry->channel;
        message.type = entry->dest == 0 || entry->dest == UINT32_MAX ? MessageType::BROADCAST : MessageType::DM_TO_US;
        message.isBootRelative = false;
        if (entry->sender == own) {
            message.ackStatus = entry->status == 2   ? AckStatus::RELAYED
                                : entry->status == 3 ? AckStatus::TIMEOUT
                                : entry->status == 4 ? AckStatus::ACKED
                                : entry->status == 5 ? AckStatus::NACKED
                                                     : AckStatus::NONE;
        } else {
            message.ackStatus = AckStatus::ACKED;
        }
        staged.push_back({message, entry->text});
    }
    for (const auto &message : liveMessages) {
        if (message.textOffset >= MESSAGE_TEXT_POOL_SIZE)
            return false;
        const size_t available = MESSAGE_TEXT_POOL_SIZE - message.textOffset;
        const auto *text = g_messagePool + message.textOffset;
        const size_t length = strnlen(text, std::min<size_t>(available, MAX_MESSAGE_SIZE));
        if (length != message.textLength || length >= MAX_MESSAGE_SIZE)
            return false;
        staged.push_back({message, std::string(text, length)});
    }

    std::deque<StoredMessage> replacement;
    if (staged.size() > UINT8_MAX)
        return false;
    size_t position = 0;
    for (auto &entry : staged) {
        if (position > UINT16_MAX || position + MAX_MESSAGE_SIZE > MESSAGE_TEXT_POOL_SIZE)
            return false;
        entry.message.textOffset = uint16_t(position);
        entry.message.textLength = uint16_t(entry.text.size());
        position += MAX_MESSAGE_SIZE;
        replacement.push_back(entry.message);
    }

    SafeFile file(filename.c_str(), true);
    bool written = true;
    {
        concurrency::LockGuard guard(spiLock);
        const uint8_t count = staged.size();
        written = file.write(&count, 1) == 1;
        for (const auto &entry : staged) {
            StoredMessageRecord record{};
            record.timestamp = entry.message.timestamp;
            record.sender = entry.message.sender;
            record.channelIndex = entry.message.channelIndex;
            record.dest = entry.message.dest;
            record.isBootRelative = entry.message.isBootRelative;
            record.ackStatus = uint8_t(entry.message.ackStatus);
            record.type = uint8_t(entry.message.type);
            record.xeddsaSigned = entry.message.xeddsaSigned;
            record.textLength = entry.message.textLength;
            std::memcpy(record.text, entry.text.data(), entry.text.size());
            written &= file.write(reinterpret_cast<const uint8_t *>(&record), sizeof(record)) == sizeof(record);
        }
    }
    if (!written || !file.close())
        return false;
    std::memset(g_messagePool, 0, MESSAGE_TEXT_POOL_SIZE);
    std::fill(g_m9TextSlots, g_m9TextSlots + M9_TEXT_SLOTS, false);
    for (const auto &entry : staged) {
        std::memcpy(g_messagePool + entry.message.textOffset, entry.text.data(), entry.text.size());
        g_messagePool[entry.message.textOffset + entry.text.size()] = '\0';
        g_m9TextSlots[entry.message.textOffset / MAX_MESSAGE_SIZE] = true;
    }
    g_poolWritePos = position;
    liveMessages.swap(replacement);
    changed();
    g_messageStoreHasUnsavedChanges = false;
    g_lastAutoSaveMs = Time::getMillis();
    return true;
#else
    (void)messages;
    return false;
#endif
}
#endif

void MessageStore::saveToFlash()
{
#ifdef M9_SLINT
    if (g_m9History.ready()) {
        for (size_t i = 0; i <= M9_HISTORY_CAPACITY && !g_m9History.durable(); ++i)
            if (!g_m9History.flushOne())
                return;
        if (!g_m9History.durable())
            return;
    }
#endif
#ifdef FSCom
    // Ensure root exists
    spiLock->lock();
    FSCom.mkdir("/");
    spiLock->unlock();

    SafeFile f(filename.c_str(),
#ifdef M9_SLINT
               true
#else
               false
#endif
    );

    spiLock->lock();
    uint8_t count = static_cast<uint8_t>(liveMessages.size());
    if (count > MAX_MESSAGES_SAVED)
        count = MAX_MESSAGES_SAVED;
    bool written = f.write(&count, 1) == 1;

    for (uint8_t i = 0; i < count; ++i) {
        written = writeMessageRecord(f, liveMessages[i]) && written;
    }
    spiLock->unlock();

    const bool closed = f.close();
#ifdef M9_SLINT
    if (!written || !closed)
        return;
#else
    (void)written;
    (void)closed;
#endif
#endif

    // Reset autosave state after any save
    g_messageStoreHasUnsavedChanges = false;
    g_lastAutoSaveMs = Time::getMillis();
}

void MessageStore::loadFromFlash()
{
    std::deque<StoredMessage>().swap(liveMessages);
    changed();
    resetMessagePool(); // reset pool when loading

#ifdef M9_SLINT
    if (m9ClearMarkerExists(filename) && !m9FinishClear(filename)) {
        g_m9History.invalidate();
        return;
    }
    const auto history = g_m9History.load(filename, nodeDB ? nodeDB->getNodeNum() : 0);
    if (history == M9History::Load::Ready) {
        m9RebuildLive(liveMessages);
        g_messageStoreHasUnsavedChanges = false;
        g_lastAutoSaveMs = Time::getMillis();
        return;
    }
    if (g_m9History.corrupted())
        return;
#endif
#ifdef FSCom
    {
        concurrency::LockGuard guard(spiLock);

        if (!FSCom.exists(filename.c_str()))
            return;

        auto f = FSCom.open(filename.c_str(), FILE_O_READ);
        if (!f) {
#ifdef M9_SLINT
            g_m9History.setCorrupt();
#endif
            return;
        }

        uint8_t count = 0;
#ifdef M9_SLINT
        if (f.readBytes(reinterpret_cast<char *>(&count), 1) != 1) {
            f.close();
            g_m9History.setCorrupt();
            return;
        }
        const auto size = f.size();
        const bool legacy = count && size == 1 + size_t(count) * sizeof(M9LegacyMessageRecord);
        if (count > MAX_MESSAGES_SAVED || (!legacy && size != 1 + size_t(count) * sizeof(StoredMessageRecord))) {
            f.close();
            g_m9History.setCorrupt();
            return;
        }
#else
        f.readBytes(reinterpret_cast<char *>(&count), 1);
#endif
        if (count > MAX_MESSAGES_SAVED)
            count = MAX_MESSAGES_SAVED;

        for (uint8_t i = 0; i < count; ++i) {
            StoredMessage m;
#ifdef M9_SLINT
            if (!(legacy ? readM9LegacyMessageRecord(f, m) : readMessageRecord(f, m))) {
                g_m9History.setCorrupt();
                break;
            }
#else
            if (!readMessageRecord(f, m))
                break;
#endif
            liveMessages.push_back(m);
        }

        f.close();
    }

    const bool pruned = pruneHiddenMessages();
#ifndef M9_SLINT
    if (pruned)
        saveToFlash();
#else
    if (history == M9History::Load::Missing && g_m9History.ready()) {
        for (const auto &message : liveMessages)
            g_m9History.remember(message, getTextFromPool(message.textOffset), false);
        g_m9History.flushOne();
    }
    (void)pruned;
#endif
#endif
    // Loading messages does not trigger an autosave
    g_messageStoreHasUnsavedChanges = false;
    g_lastAutoSaveMs = Time::getMillis();
}

#else
// If persistence is disabled, these functions become no-ops
void MessageStore::saveToFlash() {}
void MessageStore::loadFromFlash() {}
#ifdef M9_SLINT
bool MessageStore::importM9Messages(const std::vector<M9ImportedMessage> &)
{
    return false;
}
#endif
#endif

// Clear all messages (RAM + persisted queue)
void MessageStore::clearAllMessages()
{
#ifdef M9_SLINT
    if (!clearM9Chats())
        LOG_ERROR("M9 message history clear failed");
    return;
#endif
    std::deque<StoredMessage>().swap(liveMessages);
    changed();
    resetMessagePool();

#ifdef FSCom
    SafeFile f(filename.c_str(), false);
    uint8_t count = 0;

    // SafeFile already does its own spiLock in its constructor and close().
    // Avoid nesting spiLocks, as this will hang until watchdog reset!
    {
        concurrency::LockGuard guard(spiLock);
        f.write(&count, 1); // write "0 messages"
    }

    f.close();
#endif

#if ENABLE_MESSAGE_PERSISTENCE
    g_messageStoreHasUnsavedChanges = false;
    g_lastAutoSaveMs = Time::getMillis();
#endif
}

// Internal helper for targeted erasure.
template <typename Predicate> static bool eraseFirstMatch(std::deque<StoredMessage> &deque, Predicate pred)
{
    for (auto it = deque.begin(); it != deque.end(); ++it) {
        if (pred(*it)) {
#ifdef M9_SLINT
            const auto offset = it->textOffset;
#endif
            deque.erase(it);
#ifdef M9_SLINT
            releaseM9TextSlot(deque, offset);
#endif
            return true;
        }
    }
    return false;
}

#ifdef M9_SLINT
template <typename Predicate> static size_t eraseAllM9(std::deque<StoredMessage> &messages, Predicate pred)
{
    size_t count = 0;
    for (auto it = messages.begin(); it != messages.end();) {
        if (pred(*it)) {
            const auto offset = it->textOffset;
            it = messages.erase(it);
            releaseM9TextSlot(messages, offset);
            ++count;
        } else {
            ++it;
        }
    }
    return count;
}

bool MessageStore::deleteM9Chat(uint32_t id)
{
    if (!nodeDB || !g_m9History.ready() || !g_m9History.operation(M9Event::DeleteChat, id, nodeDB->getNodeNum()))
        return false;
    m9RebuildLive(liveMessages);
    changed();
    return true;
}

bool MessageStore::clearM9Chats()
{
    if (!m9CommitClear(filename))
        return false;
    std::deque<StoredMessage>().swap(liveMessages);
    resetMessagePool();
    g_m9History.invalidate();
    changed();
#if ENABLE_MESSAGE_PERSISTENCE
    g_messageStoreHasUnsavedChanges = false;
    g_lastAutoSaveMs = Time::getMillis();
#endif
    if (!m9FinishClear(filename))
        return false;
    if (nodeDB && g_m9History.load(filename, nodeDB->getNodeNum()) == M9History::Load::Missing)
        g_m9History.flushOne();
    return true;
}
#endif

bool MessageStore::pruneHiddenMessages()
{
    const auto hidden = [&](const StoredMessage &m) { return !isMessageVisible(m); };
#ifdef M9_SLINT
    if (!eraseAllM9(liveMessages, hidden))
#else
    if (!std::erase_if(liveMessages, hidden))
#endif
        return false;
    changed();
    return true;
}

// Delete oldest message (RAM + persisted queue)
void MessageStore::deleteOldestMessage()
{
#ifdef M9_SLINT
    if (g_m9History.ready() && nodeDB) {
        const auto own = nodeDB->getNodeNum();
        const auto sequence = g_m9History.oldest(0, 0, own);
        if (sequence && g_m9History.operation(M9Event::DeleteOne, sequence, own)) {
            m9RebuildLive(liveMessages);
            changed();
        }
        return;
    }
#endif
    if (!liveMessages.empty()) {
#ifdef M9_SLINT
        const auto offset = liveMessages.front().textOffset;
#endif
        liveMessages.pop_front();
#ifdef M9_SLINT
        releaseM9TextSlot(liveMessages, offset);
#endif
        changed();
    }
    saveToFlash();
}

// Delete oldest message in a specific channel
void MessageStore::deleteOldestMessageInChannel(uint8_t channel)
{
#ifdef M9_SLINT
    if (g_m9History.ready() && nodeDB) {
        const auto own = nodeDB->getNodeNum();
        const auto sequence = g_m9History.oldest(1, channel, own);
        if (sequence && g_m9History.operation(M9Event::DeleteOne, sequence, own)) {
            m9RebuildLive(liveMessages);
            changed();
        }
        return;
    }
#endif
    auto pred = [channel](const StoredMessage &m) { return m.type == MessageType::BROADCAST && m.channelIndex == channel; };
    eraseFirstMatch(liveMessages, pred);
    changed();
    saveToFlash();
}

void MessageStore::deleteAllMessagesInChannel(uint8_t channel)
{
#ifdef M9_SLINT
    if (g_m9History.ready()) {
        if (!deleteM9Chat(channel))
            LOG_ERROR("M9 channel history deletion failed");
        return;
    }
#endif
    auto pred = [channel](const StoredMessage &m) { return m.type == MessageType::BROADCAST && m.channelIndex == channel; };
#ifdef M9_SLINT
    eraseAllM9(liveMessages, pred);
#else
    std::erase_if(liveMessages, pred);
#endif
    changed();
    saveToFlash();
}

void MessageStore::deleteAllMessagesWithPeer(uint32_t peer)
{
#ifdef M9_SLINT
    if (g_m9History.ready()) {
        if (!deleteM9Chat(peer))
            LOG_ERROR("M9 peer history deletion failed");
        return;
    }
#endif
    uint32_t local = nodeDB->getNodeNum();
    auto pred = [&](const StoredMessage &m) {
        if (m.type != MessageType::DM_TO_US)
            return false;
        uint32_t other = (m.sender == local) ? m.dest : m.sender;
        return other == peer;
    };
#ifdef M9_SLINT
    eraseAllM9(liveMessages, pred);
#else
    std::erase_if(liveMessages, pred);
#endif
    changed();
    saveToFlash();
}

void MessageStore::deleteAllMessagesFromNode(uint32_t nodeNum)
{
#ifdef M9_SLINT
    if (g_m9History.ready() && nodeDB) {
        if (g_m9History.operation(M9Event::DeleteNode, nodeNum, nodeDB->getNodeNum())) {
            m9RebuildLive(liveMessages);
            changed();
        } else {
            LOG_ERROR("M9 node history deletion failed");
        }
        return;
    }
#endif
    const uint32_t local = nodeDB->getNodeNum();
    auto pred = [&](const StoredMessage &m) {
        if (m.sender == nodeNum)
            return true;
        if (m.type != MessageType::DM_TO_US)
            return false;
        return m.sender == local ? m.dest == nodeNum : m.sender == nodeNum;
    };
#ifdef M9_SLINT
    eraseAllM9(liveMessages, pred);
#else
    std::erase_if(liveMessages, pred);
#endif
    changed();
    saveToFlash();
}

// Delete oldest message in a direct chat with a node
void MessageStore::deleteOldestMessageWithPeer(uint32_t peer)
{
#ifdef M9_SLINT
    if (g_m9History.ready() && nodeDB) {
        const auto own = nodeDB->getNodeNum();
        const auto sequence = g_m9History.oldest(2, peer, own);
        if (sequence && g_m9History.operation(M9Event::DeleteOne, sequence, own)) {
            m9RebuildLive(liveMessages);
            changed();
        }
        return;
    }
#endif
    auto pred = [peer](const StoredMessage &m) {
        if (m.type != MessageType::DM_TO_US)
            return false;
        uint32_t other = (m.sender == nodeDB->getNodeNum()) ? m.dest : m.sender;
        return other == peer;
    };
    eraseFirstMatch(liveMessages, pred);
    changed();
    saveToFlash();
}

std::deque<StoredMessage> MessageStore::getChannelMessages(uint8_t channel) const
{
    std::deque<StoredMessage> result;
    for (const auto &m : liveMessages) {
        if (isMessageVisible(m) && m.type == MessageType::BROADCAST && m.channelIndex == channel) {
            result.push_back(m);
        }
    }
    return result;
}

std::deque<StoredMessage> MessageStore::getDirectMessages() const
{
    std::deque<StoredMessage> result;
    for (const auto &m : liveMessages) {
        if (isMessageVisible(m) && m.type == MessageType::DM_TO_US) {
            result.push_back(m);
        }
    }
    return result;
}

bool MessageStore::hasVisibleMessages() const
{
    for (const auto &m : liveMessages) {
        if (isMessageVisible(m))
            return true;
    }
    return false;
}

// Upgrade boot-relative timestamps once RTC is valid
// Only same-boot boot-relative messages are healed.
// Persisted boot-relative messages from old boots stay ??? forever.
void MessageStore::upgradeBootRelativeTimestamps()
{
    uint32_t nowSecs = getValidTime(RTCQuality::RTCQualityDevice, true);
    if (nowSecs == 0)
        return; // Still no valid RTC

    uint32_t bootNow = Time::getUptimeSecs();

#ifdef M9_SLINT
    if (g_m9History.ready()) {
        if (g_m9History.upgrade(nowSecs, bootNow)) {
            m9RebuildLive(liveMessages);
            changed();
        }
        return;
    }
#endif

    auto fix = [&](std::deque<StoredMessage> &dq) {
        for (auto &m : dq) {
            if (m.isBootRelative && m.timestamp <= bootNow) {
                uint32_t bootOffset = nowSecs - bootNow;
                m.timestamp += bootOffset;
                m.isBootRelative = false;
                changed();
            }
        }
    };
    fix(liveMessages);
}

const char *MessageStore::getText(const StoredMessage &msg)
{
    // Wrapper around the internal helper
    return getTextFromPool(msg.textOffset);
}

uint16_t MessageStore::storeText(const char *src, size_t len)
{
    // Wrapper around the internal helper
    return storeTextInPool(src, len);
}

#if ENABLE_MESSAGE_PERSISTENCE
void messageStoreAutosaveTick()
{
    // Called from the main loop to check autosave timing
#ifdef M9_SLINT
    static uint32_t lastHistoryAttempt = 0;
    static uint32_t lastHistoryClock = 0;
    if (g_m9History.ready() && Throttle::hasElapsed(lastHistoryClock, 1000)) {
        lastHistoryClock = Time::getMillis();
        messageStore.upgradeBootRelativeTimestamps();
    }
    if (g_m9History.ready() && !g_m9History.durable() && Throttle::hasElapsed(lastHistoryAttempt, 250)) {
        lastHistoryAttempt = Time::getMillis();
        g_m9History.flushOne();
    }
#endif
    autosaveTick(&messageStore);
}
#endif

// Global definition
MessageStore messageStore("default");
#endif
