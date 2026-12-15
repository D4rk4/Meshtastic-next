#pragma once

#include "FlipCtlInput.h"
#include "FlipCtlModel.h"
#include "slint/Raster.h"
#include "slint/GeoView.h"
#include "meshtastic/channel.pb.h"
#include <array>

namespace flipctl
{
namespace carto { class Roads; }
enum class ChannelKey { None, Default, Custom, Unknown };
ChannelKey classifyChannel(const meshtastic_Channel *list, size_t count, uint32_t id);

enum class Panel { Home, Chat, Map };
enum class Action {
    Home,
    Chat,
    Map,
    PanUp,
    PanDown,
    PanLeft,
    PanRight,
    ZoomIn,
    ZoomOut,
    Center,
    MapOptions,
    Brightness,
    Timeout,
    Alert,
    Role,
    Settings,
    Detector,
    Scanner,
    Route,
    Statistics,
    Packets,
    Ping,
    GPS
};

struct Status {
    const char *region;
    const char *preset;
    const char *role;
    const char *battery;
    const char *name;
    uint32_t own;
    uint32_t now;
    uint32_t unread;
    int brightness;
    int timeout;
    int zoom;
    bool gps;
    bool alerts;
    bool tx;
    bool locked;
    bool restored;
    bool charging = false;
};

struct Mesh {
    virtual Status status() const = 0;
    virtual Panel panel() const = 0;
    virtual const NodeStore::Records &nodes() const = 0;
    virtual const char *channelName(uint32_t id) const = 0;
    virtual ChannelKey channelKey(uint32_t id) const = 0;
    virtual uint32_t chatId() const = 0;
    virtual unsigned chatCount() const = 0;
    virtual uint32_t chatAt(unsigned index) const = 0;
    virtual const ChatHistory *history(uint32_t id) const = 0;
    virtual const char *reply(unsigned index) const = 0;
    Editor editor;
    virtual bool send(uint32_t id, const std::string &text) = 0;
    virtual const char *mapTitle() const { return "> Map"; }
    virtual const geo::View *mapView() const = 0;
    virtual bool tiles(MapPixels &pixels, bool reset, carto::Roads *roads) = 0;
    virtual bool unlock(const std::string &) { return false; }
    virtual bool pairing() const { return false; }
    virtual std::string pairingCode() const { return {}; }
    virtual bool redacted() const { return false; }
    virtual std::string info(Action) const { return {}; }
    virtual bool act(Action action, uint32_t id = 0) = 0;
};

const Raster *update(Mesh &mesh, Key key = {}, bool force = false);
} // namespace flipctl
