#pragma once

#include "configuration.h"
#include <stddef.h>
#include <stdint.h>

#if HAS_WIFI && defined(ARCH_ESP32)
namespace wifi
{
enum class NetworkSecurity : uint8_t { Open, Personal, Enterprise };
enum class ScanStatus : uint8_t { Running, Ready, Failed };

struct NetworkResult {
    char ssid[33];
    NetworkSecurity security;
    int32_t rssi;
};

class NetworkScan
{
  public:
    static constexpr size_t MAX_RESULTS = 20;
    NetworkScan() = default;
    ~NetworkScan();
    NetworkScan(const NetworkScan &) = delete;
    NetworkScan &operator=(const NetworkScan &) = delete;

    bool start();
    ScanStatus poll();
    bool stop();
    bool running() const;
    size_t count() const;
    const NetworkResult *results() const;

    static bool active();
    static bool tryAcquire();
    static void release();
    static void armScanEvent();
    static void shortenScanEventWait();

  private:
    bool restoreMode();
    NetworkResult networks[MAX_RESULTS]{};
    size_t networkCount = 0;
    ScanStatus status = ScanStatus::Failed;
    bool ownsScan = false;
    bool addedStation = false;
    bool completionSeen = false;
    uint8_t previousMode = 0;
};
} // namespace wifi
#endif
