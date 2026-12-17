#pragma once
#include "../FlipCtl.h"
#include "ToolSignal.h"
#include <algorithm>
#include <cstdio>

namespace flipctl::tools
{
template <class Config> bool adjust(Action action, Config &cfg)
{
    switch (action) {
    case Action::Brightness:
        cfg.screen_brightness = cfg.screen_brightness == 255 ? 51 : std::min(255, cfg.screen_brightness + 51);
        return true;
    case Action::Timeout:
        cfg.screen_timeout = cfg.screen_timeout == 0    ? 15
                             : cfg.screen_timeout < 30  ? 30
                             : cfg.screen_timeout < 60  ? 60
                             : cfg.screen_timeout < 120 ? 120
                                                        : 0;
        return true;
    case Action::Alert:
        cfg.alert_enabled = !cfg.alert_enabled;
        return true;
    default:
        return false;
    }
}

inline unsigned brightnessPercent(uint8_t level)
{
    return (level * 100 + 127) / 255;
}

inline bool eligible(Action action, uint32_t id, const NodeRecord &node, uint32_t own)
{
    return id && id != UINT32_MAX && id != own && (action == Action::Scanner || action == Action::Detector) && node.hopsAway == 0;
}

inline std::string signals(Action action, uint32_t own, const NodeStore::Records &peers, uint32_t now = 0)
{
    const bool scanner = action == Action::Scanner;
    std::string result = scanner ? "Recent signal levels\n" : "Direct peers\n";
    for (const auto &[id, n] : peers) {
        if (result.size() >= 230)
            break;
        if (eligible(action, id, n, own))
            result += std::string(n.user.short_name) + "   " +
                      (freshSignal(n.signalValid, n.signalAt, now) ? std::to_string(n.rssi) : "--") + " dBm\n";
    }
    return result;
}

inline std::string deviceInfo(const Status &s, unsigned nodes, unsigned packets, unsigned heapKiB, unsigned psramKiB)
{
    return std::string(s.name) + "\n" + s.role + " / " + s.region + " / " + s.preset + "\nNodes: " + std::to_string(nodes) +
           "\nPackets: " + std::to_string(packets) + "\nFree heap: " + std::to_string(heapKiB) +
           " KiB\nFree PSRAM: " + std::to_string(psramKiB) + " KiB";
}

template <class Config, class Device> bool activate(Action action, uint32_t id, const Status &status, Config &cfg, Device &device)
{
    if (status.locked)
        return false;
    switch (action) {
    case Action::Ping:
        return status.tx && device.ping();
    case Action::GPS:
        return device.toggleGps();
    case Action::Role:
        return id < 8 && device.selectRole(id);
    case Action::Route:
        return status.tx && id && id != UINT32_MAX && id != status.own && device.startRoute(id);
    case Action::Brightness:
    case Action::Timeout:
    case Action::Alert: {
        const auto level = cfg.screen_brightness;
        const auto timeout = cfg.screen_timeout;
        const auto alerts = cfg.alert_enabled;
        adjust(action, cfg);
        if (device.saveSettings())
            return true;
        cfg.screen_brightness = level;
        cfg.screen_timeout = timeout;
        cfg.alert_enabled = alerts;
        return false;
    }
    default:
        return action >= Action::Settings && action <= Action::Packets;
    }
}
} // namespace flipctl::tools
