#pragma once
#include "../FlipCtlModel.h"
#include "GeoView.h"
#include <algorithm>
#include <cstring>
#include <string_view>
#include <vector>

namespace flipctl
{
inline bool audibleTone(std::string_view tone)
{
    return !tone.empty() && !tone.starts_with("Silent:");
}
struct Place {
    int32_t lat = 0, lon = 0;
    int zoom = 0;
    int32_t altitude = 0;
    bool hasAltitude = false;
    bool valid() const { return zoom >= 1 && zoom <= 19 && geo::valid(lat, lon); }
    static Place at(geo::Point p, int z)
    {
        const double lat = std::atan(std::sinh(geo::pi * (1 - 2 * p.y))) * 180 / geo::pi;
        return {int32_t(std::lround(lat * 1e7)), int32_t(std::lround((p.x - .5) * 3600000000.)), z};
    }
};
struct Banner {
    enum class Kind { Chat, Alert, Detection };
    static constexpr uint32_t life = 8000;
    uint32_t chat = UINT32_MAX, at = 0, sender = 0;
    Kind kind = Kind::Chat;
    std::string text;
    void receive(uint32_t id, uint32_t now, bool enabled, bool muted, uint32_t from = 0, Kind type = Kind::Chat,
                 std::string_view payload = {})
    {
        if (enabled && !muted) {
            chat = id;
            at = now;
            sender = from;
            kind = type;
            text.clear();
            size_t end = std::min<size_t>(80, payload.size());
            if (end < payload.size())
                while (end && (uint8_t(payload[end]) & 0xc0) == 0x80)
                    --end;
            for (char c : payload.substr(0, end))
                text += (uint8_t(c) < 32 || uint8_t(c) == 127) ? ' ' : c;
        }
    }
    void clear() { chat = UINT32_MAX; }
    bool visible(uint32_t now) const { return chat != UINT32_MAX && now - at < life; }
};

// Full-length data and the usable LoRa payload share a two-byte protobuf length.
constexpr size_t textCapacity(size_t payload, size_t encoded, size_t budget)
{
    if (encoded < payload || encoded - payload >= budget)
        return 0;
    return std::min(payload, budget - (encoded - payload));
}

class Unread
{
    struct Item {
        uint32_t id, count, packet, sender;
    };
    std::vector<Item, NodeStoreAllocator<Item>> chats;
    uint32_t pending = 0;
    template <class Predicate> void remove(Predicate predicate)
    {
        chats.erase(std::remove_if(chats.begin(), chats.end(),
                                   [&](const Item &item) {
                                       if (!predicate(item))
                                           return false;
                                       pending -= item.count;
                                       return true;
                                   }),
                    chats.end());
    }
    const Item *latest(uint32_t id) const
    {
        for (auto it = chats.rbegin(); it != chats.rend(); ++it)
            if (it->id == id)
                return &*it;
        return nullptr;
    }

  public:
    void receive(uint32_t id, uint32_t packet = 0, uint32_t sender = 0)
    {
        for (auto it = chats.begin(); it != chats.end(); ++it)
            if (it->id == id && it->sender == sender) {
                if (pending < UINT32_MAX) {
                    ++it->count;
                    ++pending;
                }
                it->packet = packet;
                std::rotate(it, it + 1, chats.end());
                return;
            }
        // Keep only senders that can fit in the bounded M9 journal.
        if (chats.size() == 384) {
            pending -= chats.front().count;
            chats.erase(chats.begin());
        }
        if (pending < UINT32_MAX) {
            chats.push_back({id, 1, packet, sender});
            ++pending;
        }
    }
    uint32_t count(uint32_t id) const
    {
        uint32_t n = 0;
        for (const auto &item : chats)
            if (item.id == id)
                n += item.count;
        return n;
    }
    uint32_t lastPacket(uint32_t id) const
    {
        const auto *p = latest(id);
        return p ? p->packet : 0;
    }
    uint32_t lastSender(uint32_t id) const
    {
        const auto *p = latest(id);
        return p ? p->sender : 0;
    }
    uint32_t total() const { return pending; }
    void clear(uint32_t id)
    {
        remove([=](const Item &item) { return item.id == id; });
    }
    void forgetSender(uint32_t id)
    {
        remove([=](const Item &item) { return item.sender == id || item.id == id; });
    }
    void clearAll()
    {
        chats.clear();
        pending = 0;
    }
};

template <class UI, class Modules, class SaveUI, class SaveModules>
bool configureSound(UI &ui, Modules &modules, unsigned pin, bool on, SaveUI writeUI, SaveModules writeModules, bool bell = true)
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
    ext.alert_bell_buzzer = on && bell;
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
