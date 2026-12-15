#pragma once
#include <lvgl.h>
#include <map>
#include <string>
#include <vector>

struct NodeRecord {
    uint32_t id;
    struct {
        int32_t latitude, longitude;
        unsigned satellites;
        bool hasCoordinates() const { return latitude || longitude; }
    } position;
    struct { const char *short_name, *long_name; unsigned publicKeySize = 32, publicKeyHash = 42; } user;
    struct { unsigned battery_level = 73; } deviceMetrics{};
    uint32_t lastHeard = 1700000000;
    int rssi = -93, hopsAway = 0;
    float snr = 8.5f;
    unsigned channel = 0;
    bool hasDeviceMetrics = true, hasKey = true, hasBadKey = false, unmessagable = false;
};
namespace NodeStore { using Records = std::map<uint32_t, NodeRecord>; }
template <class T> using NodeStoreAllocator = std::allocator<T>;
namespace LogMessage { enum Status { eHeard, eAcked, eNoResponse, eFailed, eNone }; }
struct ChatHistory {
    struct Entry {
        std::string text;
        bool sent;
        uint32_t node;
        LogMessage::Status status = LogMessage::eAcked;
    };
    std::vector<Entry> messages;
    size_t size() const { return messages.size(); }
    const Entry &at(size_t i) const { return messages.at(i); }
};
