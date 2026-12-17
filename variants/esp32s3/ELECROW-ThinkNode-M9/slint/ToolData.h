#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <utility>
#ifdef ARCH_ESP32
#include <esp_heap_caps.h>
#endif

namespace flipctl::tools
{
struct PacketLog {
    static constexpr unsigned capacity = 200, statsCapacity = 64;
    enum class Kind : uint8_t { Text, Position, NodeInfo, Telemetry, Route, Neighbor, Other, Count };
    struct Entry {
        uint32_t from = 0;
        unsigned port = 0;
        int rssi = 0;
        bool hasRssi = false;
        uint32_t to = UINT32_MAX, at = 0, packetId = 0;
        unsigned channel = 0;
        float snr = 0;
    };
    struct NodeStats {
        uint32_t node = 0, total = 0;
        std::array<uint32_t, unsigned(Kind::Count)> counts{};
    };

  private:
    struct Storage {
        std::array<Entry, capacity> entries{};
        std::array<NodeStats, statsCapacity> stats{};
    };
    struct Free {
        void operator()(Storage *p) const
        {
            if (!p)
                return;
            p->~Storage();
#ifdef ARCH_ESP32
            heap_caps_free(p);
#else
            std::free(p);
#endif
        }
    };
    std::unique_ptr<Storage, Free> data;
    unsigned next = 0, used = 0, statsUsed = 0, statsDropped = 0;
    uint32_t statsReceived = 0;
    bool allocationFailed = false;

    bool ensure()
    {
        if (data)
            return true;
        if (allocationFailed)
            return false;
#ifdef ARCH_ESP32
        void *memory = heap_caps_malloc(sizeof(Storage), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
        void *memory = std::malloc(sizeof(Storage));
#endif
        if (!memory) {
            allocationFailed = true;
            return false;
        }
        data.reset(new (memory) Storage{});
        return true;
    }

    void countPacket(uint32_t from, unsigned port)
    {
        ++statsReceived;
        unsigned i = 0;
        while (i < statsUsed && data->stats[i].node != from)
            ++i;
        if (i == statsCapacity) {
            ++statsDropped;
            return;
        }
        if (i == statsUsed) {
            data->stats[i] = {};
            data->stats[i].node = from;
            ++statsUsed;
        }
        auto &stats = data->stats[i];
        ++stats.total;
        ++stats.counts[unsigned(kind(port))];
    }

  public:
    unsigned received = 0;
    PacketLog() = default;
    PacketLog(const PacketLog &) = delete;
    PacketLog &operator=(const PacketLog &) = delete;
    PacketLog(PacketLog &&other) noexcept { *this = std::move(other); }
    PacketLog &operator=(PacketLog &&other) noexcept
    {
        if (this != &other) {
            data = std::move(other.data);
            next = std::exchange(other.next, 0);
            used = std::exchange(other.used, 0);
            statsUsed = std::exchange(other.statsUsed, 0);
            statsDropped = std::exchange(other.statsDropped, 0);
            statsReceived = std::exchange(other.statsReceived, 0);
            allocationFailed = std::exchange(other.allocationFailed, false);
            received = std::exchange(other.received, 0);
        }
        return *this;
    }

    static Kind kind(unsigned port)
    {
        switch (port) {
        case 1:
        case 7:
        case 66:
            return Kind::Text;
        case 3:
            return Kind::Position;
        case 4:
            return Kind::NodeInfo;
        case 67:
            return Kind::Telemetry;
        case 5:
        case 70:
            return Kind::Route;
        case 71:
            return Kind::Neighbor;
        default:
            return Kind::Other;
        }
    }
    static const char *label(Kind type)
    {
        constexpr const char *names[] = {"TEXT", "POS", "INFO", "TEL", "ROUTE", "NEIGH", "OTHER"};
        return unsigned(type) < unsigned(Kind::Count) ? names[unsigned(type)] : "OTHER";
    }
    unsigned count() const { return received; }
    unsigned size() const { return used; }
    bool available() const { return !allocationFailed; }
    unsigned statisticsSize() const { return statsUsed; }
    uint32_t statisticsCount() const { return statsReceived; }
    unsigned untrackedPackets() const { return statsDropped; }
    const NodeStats *statistics(unsigned index) const { return data && index < statsUsed ? &data->stats[index] : nullptr; }
    void clearLog()
    {
        next = used = received = 0;
        allocationFailed = false;
    }
    void clearStatistics()
    {
        statsUsed = statsDropped = statsReceived = 0;
        allocationFailed = false;
    }
    void append(uint32_t from, unsigned port, int rssi, bool hasRssi = true, uint32_t to = UINT32_MAX, unsigned channel = 0,
                uint32_t at = 0, float snr = 0, uint32_t packetId = 0)
    {
        ++received;
        if (!ensure())
            return;
        data->entries[next] = {from, port, rssi, hasRssi, to, at, packetId, channel, snr};
        next = (next + 1) % capacity;
        used = std::min(used + 1, capacity);
        countPacket(from, port);
    }
    const Entry *latest(unsigned i) const
    {
        return data && i < used ? &data->entries[(next + capacity - 1 - i) % capacity] : nullptr;
    }
    std::string text() const
    {
        std::string log = "Received packets\n";
        for (unsigned i = 0; i < 6; ++i) {
            const auto *entry = latest(i);
            if (!entry)
                break;
            char line[64];
            if (entry->hasRssi)
                std::snprintf(line, sizeof(line), "!%08x   port %u   %d dBm", unsigned(entry->from), entry->port, entry->rssi);
            else
                std::snprintf(line, sizeof(line), "!%08x   port %u   -- dBm", unsigned(entry->from), entry->port);
            log += line;
            log += '\n';
        }
        return log;
    }
};

struct Stats {
    unsigned received, nodes, uiUs, mapUs, flushUs, spiUs, lcdKiB, draws;
    unsigned hits, requests, stack, heap, psramKiB;

    std::string text() const
    {
        char stats[300];
        const unsigned rate = requests ? uint64_t(hits) * 100 / requests : 0;
        std::snprintf(stats, sizeof(stats),
                      "RX %u   Nodes %u\nUI peak %u us   Map %u us\nFlush %u us   SPI hold %u us\n"
                      "LCD %u KiB   Draws %u\nIMG cache %u%%   Miss %u\nStack low %u B   Heap low %u B\nPSRAM free %u KiB",
                      received, nodes, uiUs, mapUs, flushUs, spiUs, lcdKiB, draws, rate, requests - hits, stack, heap, psramKiB);
        return stats;
    }
};
} // namespace flipctl::tools
