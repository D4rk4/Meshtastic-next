#pragma once
#include "../FlipCtlModel.h"
#include "GeoView.h"
#include <algorithm>
#include <cstring>
#include <string_view>

namespace flipctl
{
inline bool audibleTone(std::string_view tone)
{
    return !tone.empty() && !tone.starts_with("Silent:");
}
struct Place {
    int32_t lat = 0, lon = 0;
    int zoom = 0;
    bool valid() const { return zoom >= 1 && zoom <= 19 && geo::valid(lat, lon); }
    static Place at(geo::Point p, int z)
    {
        const double lat = std::atan(std::sinh(geo::pi * (1 - 2 * p.y))) * 180 / geo::pi;
        return {int32_t(std::lround(lat * 1e7)), int32_t(std::lround((p.x - .5) * 3600000000.)), z};
    }
};
struct Banner {
    static constexpr uint32_t life = 8000;
    uint32_t chat = UINT32_MAX, at = 0, sender = 0;
    void receive(uint32_t id, uint32_t now, bool enabled, bool muted, uint32_t from = 0)
    {
        if (enabled && !muted) {
            chat = id;
            at = now;
            sender = from;
        }
    }
    void clear() { chat = UINT32_MAX; }
    bool visible(uint32_t now) const { return chat != UINT32_MAX && now - at < life; }
};

template <class UI, class Modules, class SaveUI, class SaveModules>
bool configureSound(UI &ui, Modules &modules, unsigned pin, bool on, SaveUI writeUI, SaveModules writeModules)
{
    const auto oldFlag = ui.alert_enabled;
    const auto oldPresent = modules.has_external_notification;
    auto &ext = modules.external_notification;
    const auto before = ext;
    ui.alert_enabled = on;
    if (!writeUI()) {
        ui.alert_enabled = oldFlag;
        return false;
    }
    modules.has_external_notification = true;
    ext.alert_message_buzzer = on;
    if (!on)
        ext.alert_bell_buzzer = false;
    if (on) {
        ext.enabled = true;
        ext.output_buzzer = pin;
        ext.use_pwm = true;
        ext.use_i2s_as_buzzer = false;
        if (!ext.output_ms)
            ext.output_ms = 1000;
    }
    if (writeModules())
        return true;
    ext = before;
    modules.has_external_notification = oldPresent;
    ui.alert_enabled = oldFlag;
    writeUI();
    return false;
}

struct Criteria {
    enum Mark : unsigned { Chat = 1, Location = 2, Telemetry = 4, Air = 8 };
    unsigned flags = 0, channel = 0, highlight = 0;
    int hops = 0; // Positive is minimum, negative is maximum.
    bool known = false;
    std::string name, mark;
    static constexpr unsigned online = 2, direct = 4, located = 8, verified = 16;
    static bool matches(std::string_view text, std::string_view query)
    {
        auto lower = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : int(c); };
        return std::search(text.begin(), text.end(), query.begin(), query.end(),
                           [&](char a, char b) { return lower(a) == lower(b); }) != text.end();
    }
    static bool named(const NodeRecord &node, std::string_view query)
    {
        return matches(node.user.short_name, query) || matches(node.user.long_name, query);
    }
    bool active() const { return flags || channel || known || hops || !name.empty(); }
    bool accept(const NodeRecord &node, bool isOnline) const
    {
        if ((channel && channel != node.channel + 1) || (known && node.unknown) || ((flags & online) && !isOnline) ||
            ((flags & direct) && node.hopsAway != 0) || ((flags & located) && !node.position.hasCoordinates()) ||
            ((flags & verified) && (!node.hasKey || node.hasBadKey)))
            return false;
        if (hops && (node.hopsAway < 0 || (hops > 0 ? node.hopsAway < hops : node.hopsAway > -hops)))
            return false;
        if (name.empty())
            return true;
        const bool exclude = name.front() == '!';
        auto pattern = std::string_view(name).substr(exclude);
        return pattern.empty() || named(node, pattern) != exclude;
    }
    bool highlighted(const NodeRecord &node) const
    {
        return ((highlight & Chat) && node.hasChat) || ((highlight & Location) && node.position.hasCoordinates()) ||
               ((highlight & Telemetry) && node.hasDeviceMetrics) || ((highlight & Air) && node.hasAir) ||
               (!mark.empty() && named(node, mark));
    }
};
} // namespace flipctl
