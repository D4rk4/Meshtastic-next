#include "WiFiNetworkScan.h"

#if HAS_WIFI && defined(ARCH_ESP32)
#include "UptimeClock.h"
#include "mesh/Throttle.h"
#include <WiFi.h>
#include <atomic>
#include <esp_wifi.h>
#include <string.h>

namespace wifi
{
namespace
{
std::atomic_bool scanReserved{false};
std::atomic_bool abandonedScan{false};
std::atomic_uint32_t eventState{0};
std::atomic_uint32_t eventStarted{0};
std::atomic_uint32_t eventTimeout{0};
bool scanEventHandlerRegistered = false;

void onScanDone(WiFiEvent_t)
{
    eventState.fetch_and(~uint32_t{1});
}

bool awaitingScanEvent()
{
    uint32_t state = eventState.load();
    if ((state & 1U) && Throttle::hasElapsed(eventStarted.load(), eventTimeout.load()))
        eventState.compare_exchange_strong(state, state & ~uint32_t{1});
    return (eventState.load() & 1U) != 0;
}

bool validSsid(const uint8_t *ssid, size_t length)
{
    if (!length || length > 32)
        return false;
    for (size_t i = 0; i < length;) {
        const uint8_t c = ssid[i];
        if (c < 0x20 || c == 0x7f)
            return false;
        if (c < 0x80) {
            ++i;
            continue;
        }
        size_t bytes = 0;
        if (c >= 0xc2 && c <= 0xdf)
            bytes = 2;
        else if (c >= 0xe0 && c <= 0xef)
            bytes = 3;
        else if (c >= 0xf0 && c <= 0xf4)
            bytes = 4;
        if (!bytes || i + bytes > length)
            return false;
        for (size_t j = 1; j < bytes; ++j) {
            if ((ssid[i + j] & 0xc0) != 0x80)
                return false;
        }
        if ((c == 0xe0 && ssid[i + 1] < 0xa0) || (c == 0xed && ssid[i + 1] >= 0xa0) || (c == 0xf0 && ssid[i + 1] < 0x90) ||
            (c == 0xf4 && ssid[i + 1] >= 0x90))
            return false;
        i += bytes;
    }
    return true;
}

bool supportedSecurity(wifi_auth_mode_t auth, NetworkSecurity &security)
{
    switch (auth) {
    case WIFI_AUTH_OPEN:
        security = NetworkSecurity::Open;
        return true;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:
#if defined(CONFIG_ESP_WIFI_ENABLE_WPA3_SAE) && CONFIG_ESP_WIFI_ENABLE_WPA3_SAE
    case WIFI_AUTH_WPA3_PSK:
#endif
        security = NetworkSecurity::Personal;
        return true;
    case WIFI_AUTH_WPA2_ENTERPRISE:
        security = NetworkSecurity::Enterprise;
        return true;
    default:
        return false;
    }
}

void addNetwork(NetworkResult *networks, size_t &count, const char *ssid, NetworkSecurity security, int32_t rssi)
{
    size_t index = 0;
    for (; index < count; ++index) {
        if (networks[index].security == security && strcmp(networks[index].ssid, ssid) == 0)
            break;
    }
    if (index < count) {
        if (rssi <= networks[index].rssi)
            return;
        networks[index].rssi = rssi;
    } else {
        if (count < NetworkScan::MAX_RESULTS)
            index = count++;
        else if (rssi > networks[count - 1].rssi)
            index = count - 1;
        else
            return;
        strcpy(networks[index].ssid, ssid);
        networks[index].security = security;
        networks[index].rssi = rssi;
    }
    while (index && networks[index].rssi > networks[index - 1].rssi) {
        const NetworkResult previous = networks[index - 1];
        networks[index - 1] = networks[index];
        networks[index] = previous;
        --index;
    }
}
} // namespace

bool NetworkScan::active()
{
    return scanReserved.load() || awaitingScanEvent() || WiFi.scanComplete() == WIFI_SCAN_RUNNING;
}

bool NetworkScan::tryAcquire()
{
    bool expected = false;
    if (!scanReserved.compare_exchange_strong(expected, true))
        return false;
    if (awaitingScanEvent()) {
        release();
        return false;
    }
    const int state = WiFi.scanComplete();
    if (state == WIFI_SCAN_RUNNING) {
        release();
        return false;
    }
    if (abandonedScan.exchange(false)) {
        if (state >= 0)
            WiFi.scanDelete();
    } else if (state >= 0) {
        release();
        return false;
    }
    if (!scanEventHandlerRegistered) {
        scanEventHandlerRegistered = WiFi.onEvent(onScanDone, ARDUINO_EVENT_WIFI_SCAN_DONE) != 0;
        if (!scanEventHandlerRegistered) {
            release();
            return false;
        }
    }
    return true;
}

void NetworkScan::release()
{
    scanReserved.store(false);
}

void NetworkScan::armScanEvent()
{
    eventStarted.store(Time::getMillis());
    eventTimeout.store(60000);
    eventState.store(((eventState.load() & ~uint32_t{1}) + 2U) | 1U);
}

void NetworkScan::shortenScanEventWait()
{
    eventStarted.store(Time::getMillis());
    eventTimeout.store(3000);
}

NetworkScan::~NetworkScan()
{
    stop();
}

bool NetworkScan::restoreMode()
{
    if (!addedStation)
        return true;
    const auto expected = static_cast<wifi_mode_t>(previousMode | WIFI_MODE_STA);
    if (WiFi.getMode() == expected && !WiFi.enableSTA(false))
        return false;
    addedStation = false;
    return true;
}

bool NetworkScan::start()
{
    if (ownsScan || !restoreMode())
        return false;
    status = ScanStatus::Failed;
    networkCount = 0;
    if (!tryAcquire())
        return false;
    previousMode = static_cast<uint8_t>(WiFi.getMode());
    addedStation = !(previousMode & WIFI_MODE_STA);
    completionSeen = false;
    armScanEvent();
    if (WiFi.scanNetworks(true, false, false, 120) != WIFI_SCAN_RUNNING) {
        shortenScanEventWait();
        restoreMode();
        release();
        return false;
    }
    ownsScan = true;
    status = ScanStatus::Running;
    return true;
}

ScanStatus NetworkScan::poll()
{
    if (!ownsScan)
        return status;
    const int found = WiFi.scanComplete();
    if (found == WIFI_SCAN_RUNNING)
        return ScanStatus::Running;
    if (found < 0) {
        stop();
        return ScanStatus::Failed;
    }
    if (awaitingScanEvent()) {
        if (!completionSeen) {
            shortenScanEventWait();
            completionSeen = true;
        }
        if (awaitingScanEvent())
            return ScanStatus::Running;
    }
    for (int i = 0; i < found; ++i) {
        const auto *ap = static_cast<const wifi_ap_record_t *>(WiFiScanClass::getScanInfoByIndex(i));
        if (!ap)
            continue;
        const size_t length = strnlen(reinterpret_cast<const char *>(ap->ssid), sizeof(ap->ssid));
        NetworkSecurity security;
        if (validSsid(ap->ssid, length) && supportedSecurity(ap->authmode, security))
            addNetwork(networks, networkCount, reinterpret_cast<const char *>(ap->ssid), security, ap->rssi);
    }
    WiFi.scanDelete();
    ownsScan = false;
    status = restoreMode() ? ScanStatus::Ready : ScanStatus::Failed;
    release();
    return status;
}

bool NetworkScan::stop()
{
    if (!ownsScan) {
        status = ScanStatus::Failed;
        networkCount = 0;
        return restoreMode();
    }
    const int state = WiFi.scanComplete();
    bool cleared = true;
    if (awaitingScanEvent())
        shortenScanEventWait();
    if (state < 0 && esp_wifi_scan_stop() != ESP_OK && WiFi.scanComplete() < 0) {
        const bool restored = restoreMode();
        if (!restored || (WiFi.getMode() & WIFI_MODE_STA)) {
            abandonedScan.store(true);
            ownsScan = false;
            status = ScanStatus::Failed;
            networkCount = 0;
            release();
            return false;
        }
    } else if (state < 0) {
        cleared = esp_wifi_clear_ap_list() == ESP_OK;
    }
    WiFi.scanDelete();
    ownsScan = false;
    status = ScanStatus::Failed;
    networkCount = 0;
    const bool restored = restoreMode();
    release();
    return restored && cleared;
}

bool NetworkScan::running() const
{
    return ownsScan;
}

size_t NetworkScan::count() const
{
    return networkCount;
}

const NetworkResult *NetworkScan::results() const
{
    return networks;
}
} // namespace wifi
#endif
