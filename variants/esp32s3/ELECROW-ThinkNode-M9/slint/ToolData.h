#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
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
    static constexpr unsigned capacity = 200, statsCapacity = 4096;
    enum class Kind : uint8_t { Text, Position, NodeInfo, Telemetry, Route, Neighbor, Other, Count };
    struct Extra {
        uint8_t telemetry = 0, towardsCount = 0, backCount = 0;
        std::array<uint32_t, 8> towards{}, back{};
    };
    struct Entry {
        uint32_t from = 0;
        unsigned port = 0;
        int rssi = 0;
        bool hasRssi = false;
        uint32_t to = UINT32_MAX, at = 0, packetId = 0;
        unsigned channel = 0;
        float snr = 0;
        Extra extra{};
    };
    struct NodeStats {
        uint32_t node = 0, total = 0;
        std::array<uint32_t, unsigned(Kind::Count)> counts{};
    };

  private:
    struct Storage {
        std::array<Entry, capacity> entries{};
    };
    struct Free {
        template <class T> void operator()(T *p) const
        {
            if (!p)
                return;
            p->~T();
#ifdef ARCH_ESP32
            heap_caps_free(p);
#else
            std::free(p);
#endif
        }
    };
    std::unique_ptr<Storage, Free> data;
    std::unique_ptr<NodeStats, Free> stats;
    unsigned next = 0, used = 0, statsUsed = 0, statsAllocated = 0, statsDropped = 0;
    uint32_t statsReceived = 0;
    bool allocationFailed = false, statsAllocationFailed = false;

    static void *allocate(size_t bytes)
    {
#ifdef ARCH_ESP32
        return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
        return std::malloc(bytes);
#endif
    }

    bool ensure()
    {
        if (data)
            return true;
        if (allocationFailed)
            return false;
        void *memory = allocate(sizeof(Storage));
        if (!memory) {
            allocationFailed = true;
            return false;
        }
        data.reset(new (memory) Storage{});
        return true;
    }

    bool growStats()
    {
        if (statsAllocationFailed || statsAllocated >= statsCapacity)
            return false;
        const unsigned count = std::min(statsCapacity, statsAllocated ? statsAllocated * 2 : 16u);
        auto *memory = static_cast<NodeStats *>(allocate(sizeof(NodeStats) * count));
        if (!memory) {
            statsAllocationFailed = true;
            return false;
        }
        for (unsigned i = 0; i < count; ++i)
            new (memory + i) NodeStats{};
        if (statsUsed)
            std::copy_n(stats.get(), statsUsed, memory);
        stats.reset(memory);
        statsAllocated = count;
        return true;
    }

    void countPacket(uint32_t from, unsigned port)
    {
        ++statsReceived;
        unsigned i = 0;
        while (i < statsUsed && stats.get()[i].node != from)
            ++i;
        if (i == statsUsed) {
            if (statsUsed == statsAllocated && !growStats()) {
                ++statsDropped;
                return;
            }
            stats.get()[i] = {};
            stats.get()[i].node = from;
            ++statsUsed;
        }
        auto &node = stats.get()[i];
        if (node.total != std::numeric_limits<uint32_t>::max())
            ++node.total;
        auto &count = node.counts[unsigned(kind(port))];
        if (count != std::numeric_limits<uint32_t>::max())
            ++count;
        while (i && (stats.get()[i].total > stats.get()[i - 1].total ||
                     (stats.get()[i].total == stats.get()[i - 1].total && stats.get()[i].node < stats.get()[i - 1].node))) {
            std::swap(stats.get()[i], stats.get()[i - 1]);
            --i;
        }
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
            stats = std::move(other.stats);
            next = std::exchange(other.next, 0);
            used = std::exchange(other.used, 0);
            statsUsed = std::exchange(other.statsUsed, 0);
            statsAllocated = std::exchange(other.statsAllocated, 0);
            statsDropped = std::exchange(other.statsDropped, 0);
            statsReceived = std::exchange(other.statsReceived, 0);
            allocationFailed = std::exchange(other.allocationFailed, false);
            statsAllocationFailed = std::exchange(other.statsAllocationFailed, false);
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
    static const char *portLabel(unsigned port)
    {
        switch (port) {
        case 0:
            return "UNKNOWN";
        case 1:
        case 7:
            return "TEXT";
        case 2:
            return "HARDWARE";
        case 3:
            return "POSITION";
        case 4:
            return "NODE INFO";
        case 5:
            return "ROUTING";
        case 6:
            return "ADMIN";
        case 8:
            return "WAYPOINT";
        case 9:
            return "AUDIO";
        case 10:
            return "SENSOR";
        case 32:
            return "REPLY";
        case 33:
            return "IP TUNNEL";
        case 34:
            return "PAXCOUNTER";
        case 64:
            return "SERIAL";
        case 65:
            return "STORE FORWARD";
        case 66:
            return "RANGE TEST";
        case 67:
            return "TELEMETRY";
        case 68:
            return "ZPS";
        case 69:
            return "SIMULATOR";
        case 70:
            return "TRACEROUTE";
        case 71:
            return "NEIGHBOR INFO";
        case 72:
            return "ATAK";
        case 73:
            return "MAP REPORT";
        case 74:
            return "POWER STRESS";
        case 256:
            return "PRIVATE";
        case 257:
            return "ATAK FORWARDER";
        default:
            return nullptr;
        }
    }
    static const char *telemetryLabel(unsigned tag)
    {
        switch (tag) {
        case 2:
            return "DEVICE";
        case 3:
            return "ENVIRONMENT";
        case 4:
            return "AIR QUALITY";
        case 5:
            return "POWER";
        case 6:
            return "LOCAL STATS";
        case 7:
            return "HEALTH";
        case 8:
            return "HOST";
        case 9:
            return "TRAFFIC";
        case 11:
            return "SOIL / WATER";
        default:
            return "";
        }
    }
    unsigned count() const { return received; }
    unsigned size() const { return used; }
    bool available() const { return !allocationFailed; }
    unsigned statisticsSize() const { return statsUsed; }
    uint32_t statisticsCount() const { return statsReceived; }
    unsigned untrackedPackets() const { return statsDropped; }
    const NodeStats *statistics(unsigned index) const { return stats && index < statsUsed ? &stats.get()[index] : nullptr; }
    void clearLog()
    {
        next = used = received = 0;
        allocationFailed = false;
    }
    void clearStatistics()
    {
        statsUsed = statsDropped = statsReceived = 0;
        stats.reset();
        statsAllocated = 0;
        statsAllocationFailed = false;
        allocationFailed = false;
    }
    void append(uint32_t from, unsigned port, int rssi, bool hasRssi = true, uint32_t to = UINT32_MAX, unsigned channel = 0,
                uint32_t at = 0, float snr = 0, uint32_t packetId = 0)
    {
        append(from, port, rssi, hasRssi, to, channel, at, snr, packetId, Extra{});
    }
    void append(uint32_t from, unsigned port, int rssi, bool hasRssi, uint32_t to, unsigned channel, uint32_t at, float snr,
                uint32_t packetId, const Extra &extra)
    {
        ++received;
        if (!ensure())
            return;
        data->entries[next] = {from, port, rssi, hasRssi, to, at, packetId, channel, snr, extra};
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
