#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace flipctl::legacy
{
constexpr size_t HEADER = 24, MAX_PAYLOAD = 232, MAX_TEXT = 232, MAX_DELETIONS = 1024, MAX_RECORDS = 180;

struct Record {
    uint32_t timestamp = 0, from = 0, to = 0;
    uint8_t channel = 0, status = 0;
    bool trash = false;
    std::string text;
};

inline uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

inline bool logNumber(std::string_view name, uint32_t &out)
{
    const auto slash = name.find_last_of('/');
    if (slash != std::string_view::npos)
        name.remove_prefix(slash + 1);
    if (name.size() < 14 || name.substr(0, 4) != "log_" || name.substr(name.size() - 4) != ".log")
        return false;
    const auto digits = name.substr(4, name.size() - 8);
    if (digits.size() < 6 || digits.size() > 10)
        return false;
    uint32_t number = 0;
    for (char c : digits) {
        if (c < '0' || c > '9')
            return false;
        const uint32_t digit = unsigned(c - '0');
        if (number > (UINT32_MAX - digit) / 10)
            return false;
        number = number * 10 + digit;
    }
    if (!number)
        return false;
    out = number;
    return true;
}

inline bool validText(const uint8_t *p, size_t size)
{
    for (size_t i = 0; i < size;) {
        const uint8_t first = p[i++];
        if (first < 0x80) {
            if ((first < 0x20 && first != '\n' && first != '\r' && first != '\t') || first == 0x7f)
                return false;
            continue;
        }
        if (first < 0xc2 || first > 0xf4)
            return false;
        const unsigned n = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (i + n > size || (first == 0xe0 && p[i] < 0xa0) || (first == 0xed && p[i] >= 0xa0) || (first == 0xf0 && p[i] < 0x90) ||
            (first == 0xf4 && p[i] >= 0x90))
            return false;
        for (unsigned j = 0; j < n; ++j)
            if ((p[i++] & 0xc0) != 0x80)
                return false;
    }
    return true;
}

enum class Read { Record, End, Invalid };

template <class Reader> Read read(Reader &source, Record &out)
{
    uint8_t header[HEADER];
    const size_t count = source.read(header, sizeof(header));
    if (!count)
        return Read::End;
    if (count != sizeof(header))
        return Read::Invalid;
    const size_t size = header[0] | (size_t(header[1]) << 8);
    if (size > MAX_PAYLOAD || header[20] >= 8 || header[21] > 7 || header[22] > 1 || (header[22] && size))
        return Read::Invalid;
    uint8_t bytes[MAX_PAYLOAD];
    if (size && source.read(bytes, size) != size)
        return Read::Invalid;
    size_t length = 0;
    while (length < size && bytes[length])
        ++length;
    if (!validText(bytes, length))
        return Read::Invalid;
    if (length > MAX_TEXT) {
        length = MAX_TEXT;
        while (length && (bytes[length] & 0xc0) == 0x80)
            --length;
    }
    const uint64_t stamp = uint64_t(le32(header + 4)) | (uint64_t(le32(header + 8)) << 32);
    out.timestamp = stamp <= UINT32_MAX ? uint32_t(stamp) : 0;
    out.from = le32(header + 12);
    out.to = le32(header + 16);
    out.channel = header[20];
    out.status = header[21];
    out.trash = header[22];
    out.text.assign(reinterpret_cast<const char *>(bytes), length);
    return Read::Record;
}

// One refill and a bounded record batch per cooperative UI tick.
struct Stream {
    enum class State { Pending, Complete, Failed };
    uint8_t bytes[4096];
    size_t pos = 0, end = 0, loaded = 0;
    static constexpr uint64_t initialHash = 14695981039346656037ULL;
    uint64_t hash = initialHash;

    size_t read(uint8_t *dst, size_t count)
    {
        count = std::min(count, end - pos);
        memcpy(dst, bytes + pos, count);
        pos += count;
        return count;
    }

    template <class Fetch, class Visit> State step(size_t total, Fetch fetch, Visit visit)
    {
        if (loaded < total && end - pos < HEADER + MAX_PAYLOAD) {
            end -= pos;
            memmove(bytes, bytes + pos, end);
            pos = 0;
            const size_t n = std::min(total - loaded, sizeof(bytes) - end);
            if (fetch(bytes + end, n) != n)
                return State::Failed;
            for (size_t i = end; i < end + n; ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ULL;
            loaded += n;
            end += n;
        }
        for (unsigned i = 0; i < 32 && pos < end; ++i) {
            if (loaded < total && end - pos < HEADER + MAX_PAYLOAD)
                break;
            Record record;
            if (legacy::read(*this, record) != Read::Record || !visit(record))
                return State::Failed;
        }
        return loaded == total && pos == end ? State::Complete : State::Pending;
    }
};

struct Conversation {
    uint32_t first = 0, second = 0;
    uint8_t channel = 0;
    bool broadcast = false;
};

inline Conversation conversation(const Record &record)
{
    if (record.to == 0 || record.to == UINT32_MAX)
        return {0, 0, record.channel, true};
    return {std::min(record.from, record.to), std::max(record.from, record.to), 0, false};
}

inline bool same(const Conversation &a, const Conversation &b)
{
    return a.first == b.first && a.second == b.second && a.channel == b.channel && a.broadcast == b.broadcast;
}

inline bool same(const Record &a, const Record &b)
{
    return a.timestamp == b.timestamp && a.from == b.from && a.to == b.to && a.channel == b.channel && a.text == b.text;
}

class Collector
{
    struct Deletion {
        Conversation chat;
        uint32_t sequence;
    };
    uint32_t own, allDeleted = 0;
    std::vector<Deletion> deletions;
    std::vector<Record> result;

  public:
    explicit Collector(uint32_t node) : own(node) {}

    bool recordDeletion(const Record &record, uint32_t sequence)
    {
        if (!record.trash)
            return true;
        if (!record.from && !record.to && !record.channel) {
            allDeleted = sequence;
            return true;
        }
        const auto chat = conversation(record);
        for (auto &item : deletions) {
            if (same(item.chat, chat)) {
                item.sequence = sequence;
                return true;
            }
        }
        if (deletions.size() >= MAX_DELETIONS)
            return false;
        deletions.push_back({chat, sequence});
        return true;
    }

    template <class Duplicate> void recordMessage(const Record &record, uint32_t sequence, Duplicate duplicate)
    {
        if (record.trash || record.status == 6 || record.text.empty() || !record.from || record.from == UINT32_MAX ||
            sequence <= allDeleted)
            return;
        const auto chat = conversation(record);
        if (!chat.broadcast && record.from != own && record.to != own)
            return;
        for (const auto &item : deletions)
            if (same(item.chat, chat) && sequence <= item.sequence)
                return;
        if (duplicate(record))
            return;
        for (const auto &old : result)
            if (same(old, record))
                return;
        if (result.size() == MAX_RECORDS)
            result.erase(result.begin());
        result.push_back(record);
    }

    const std::vector<Record> &messages() const { return result; }
};
} // namespace flipctl::legacy
