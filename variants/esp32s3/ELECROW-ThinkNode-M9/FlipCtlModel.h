#pragma once
#include "slint/Motion.h"
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#ifdef ARCH_ESP32
#include <esp_heap_caps.h>
#endif

namespace flipctl
{
// The snapshot is read and refreshed on the cooperative firmware thread.
template <class T> struct NodeStoreAllocator {
    using value_type = T;
    NodeStoreAllocator() = default;
    template <class U> NodeStoreAllocator(const NodeStoreAllocator<U> &) {}
    template <class U> bool operator==(const NodeStoreAllocator<U> &) const { return true; }
    T *allocate(size_t n)
    {
#ifdef ARCH_ESP32
        if (auto *p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))
            return static_cast<T *>(p);
#endif
        auto *p = static_cast<T *>(std::malloc(n * sizeof(T)));
        if (!p)
            std::abort();
        return p;
    }
    void deallocate(T *p, size_t) { std::free(p); }
};

struct NodeSensors {
    bool position = false, power = false, temperature = false, humidity = false, pressure = false;
    int altitude = 0;
    float volts = 0, celsius = 0, percent = 0, hpa = 0;
    bool air = false, environmentPower = false, current = false;
    unsigned iaq = 0;
    float sensorVolts = 0, milliamps = 0;
};
struct NodeRecord {
    uint32_t id = 0;
    struct {
        int32_t latitude = 0, longitude = 0;
        unsigned satellites = 0;
        uint32_t timestamp = 0;
        bool hasCoordinates() const { return latitude || longitude; }
    } position;
    Motion motion;
    struct {
        char short_name[5]{}, long_name[41]{};
        unsigned publicKeySize = 0, publicKeyHash = 0;
    } user;
    struct {
        unsigned battery_level = 0;
    } deviceMetrics;
    uint32_t lastHeard = 0, signalSequence = 0, signalAt = 0;
    int rssi = 0, hopsAway = -1;
    float snr = 0;
    unsigned channel = 0;
    bool unknown = false, hasAir = false, hasChat = false, signalValid = false;
    bool favorite = false, hasDeviceMetrics = false, hasKey = false, hasBadKey = false, unmessagable = false, stale = false;
};
namespace NodeStore
{
using Records = std::map<uint32_t, NodeRecord, std::less<uint32_t>, NodeStoreAllocator<std::pair<const uint32_t, NodeRecord>>>;
}
enum class LogMessage { eHeard, eAcked, eNoResponse, eFailed, eNone };
struct ChatHistory {
    struct Entry {
        std::string text;
        bool sent;
        uint32_t node;
        LogMessage status = LogMessage::eNone;
        uint32_t timestamp = 0;
        uint32_t packetId = 0;
    };
    std::vector<Entry, NodeStoreAllocator<Entry>> messages;
    size_t size() const { return messages.size(); }
    const Entry &at(size_t i) const { return messages[i]; }
};
} // namespace flipctl
