#pragma once

#include "FlipCtlInput.h"
#include "FlipCtlModel.h"
#include "meshtastic/channel.pb.h"
#include "slint/Behavior.h"
#include "slint/Connection.h"
#include "slint/GeoView.h"
#include "slint/Language.h"
#include "slint/MapTransfer.h"
#include "slint/MqttProfile.h"
#include "slint/RadioProfile.h"
#include "slint/RadioSettings.h"
#include "slint/Raster.h"
#include "slint/ScreenLock.h"
#include "slint/ToolActions.h"
#include "slint/ToolData.h"
#include "slint/ToolSignal.h"
#include <array>

namespace flipctl
{
namespace carto
{
class Roads;
}
enum class ChannelKey { None, Default, Custom, Unknown };
ChannelKey classifyChannel(const meshtastic_Channel *list, size_t count, uint32_t id);

enum class ImportState { Idle, Reading, Done, Failed };
enum class DeviceOp : uint8_t {
    Reboot,
    Shutdown,
    ResetConfig,
    Program,
    Backup,
    Restore,
    Mount,
    Eject,
    Repair,
    Import,
    DeleteChat,
    Favorite,
    Backlight,
    Language,
    Theme,
    Ringtone,
    BannerAlert,
    TimeoutSeconds,
    Connectivity,
    Address,
    DisableBle,
    ClearNodes,
    ClearChats,
    RefreshBackup,
    ShareContact,
    ShareChannel,
    GenerateKey,
    Units,
    BrokerProfile,
    RoutingProfile,
    RadioProfileMenu,
    SmartProfile,
    FileServer
};
enum class Panel { Home, Chat, Map };
enum class Action {
    Home,
    Chat,
    Map,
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
    bool localFix = false;
};

class ShareQr;
struct Mesh {
    virtual Status status() const = 0;
    virtual Panel panel() const = 0;
    virtual uint32_t nodeRevision() const { return 0; }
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
    virtual const char *mapTitle() const { return "> Garmin / OSM"; }
    virtual geo::View &mapView() = 0;
    virtual bool drawMap(MapPixels &pixels, bool reset, carto::Roads *roads) = 0;
    virtual bool unlock(const std::string &) { return false; }
    virtual bool screenLocked() const { return false; }
    virtual bool unlockScreen(const std::string &) { return false; }
    virtual bool pinPaused() const { return false; }
    virtual unsigned protection() const { return 0; }
    virtual bool protect(unsigned, const std::string &) { return false; }
    virtual std::string setting(Pref, unsigned) const { return {}; }
    virtual unsigned choices(Pref) const { return 0; }
    virtual std::string choice(Pref, unsigned) const { return {}; }
    virtual bool apply(Pref, unsigned, const std::string &) { return false; }
    virtual NodeSensors sensors(uint32_t) const { return {}; }
    virtual ImportState importState() const { return ImportState::Idle; }
    virtual void cancelImport() {}
    virtual bool startMapTransfer() { return false; }
    virtual void stopMapTransfer() {}
    virtual MapTransferStatus mapTransferStatus() const { return {}; }
    virtual bool inverted() const { return false; }
    virtual Language uiLanguage() const { return Language::English; }
    virtual std::string describe(DeviceOp) const { return {}; }
    virtual bool perform(DeviceOp, uint32_t = 0) { return false; }
    virtual tools::ActiveTools *activeTools() { return nullptr; }
    virtual bool clearToolStats() { return false; }
    virtual bool clearPacketLog() { return false; }
    virtual bool detectorPing() { return false; }
    virtual uint32_t requestPosition(uint32_t, uint8_t) { return 0; }
    virtual unsigned routeHops() const { return 0; }
    virtual uint32_t routeHop(unsigned) const { return 0; }
    virtual bool routeReturning(unsigned) const { return false; }
    virtual MqttProfile brokerDefaults() const { return {}; }
    virtual MqttProfile mqttProfile() const { return {}; }
    virtual ChannelRoute channelRoute(unsigned) const { return {}; }
    virtual unsigned channelPrecisionLimit(unsigned) const { return 0; }
    virtual bool saveMqtt(const MqttProfile &, const std::string &, bool) { return false; }
    virtual bool saveRoute(unsigned, const ChannelRoute &) { return false; }
    virtual RadioProfile radioProfile() const { return {}; }
    virtual PositionProfile positionProfile() const { return {}; }
    virtual bool saveRadio(const RadioProfile &) { return false; }
    virtual bool savePosition(const PositionProfile &) { return false; }
    virtual Connection connection() const { return {}; }
    virtual IPv4 networkAddress() const { return {}; }
    virtual bool storeAddress(const IPv4 &) { return false; }
    virtual Criteria criteria() const { return {}; }
    virtual bool saveCriteria(const Criteria &) { return false; }
    virtual Place homePosition() const { return {}; }
    virtual bool saveHome(Place) { return false; }
    virtual bool setFixed(Place) { return false; }
    virtual bool fixed() const { return false; }
    virtual bool imperial() const { return false; }
    virtual bool shareContact(ShareQr &) { return false; }
    virtual bool shareChannel(unsigned, ShareQr &) { return false; }
    virtual bool generateChannelKey(unsigned) { return false; }
    struct RadioSample {
        uint32_t at = 0;
        int rssi = 0;
        float snr = 0;
        bool valid = false;
    } lastRadio;
    Banner banner;
    virtual std::string_view preview(uint32_t id) const
    {
        auto *h = history(id);
        return h && h->size() ? std::string_view(h->at(h->size() - 1).text) : std::string_view{};
    }
    virtual bool pairing() const { return false; }
    virtual std::string pairingCode() const { return {}; }
    virtual bool redacted() const { return false; }
    virtual const tools::PacketLog *packetLog() const { return nullptr; }
    virtual tools::Stats toolStats() const { return {}; }
    virtual std::string info(Action) const { return {}; }
    virtual bool act(Action action, uint32_t id = 0) = 0;
};

const Raster *update(Mesh &mesh, Key key = {}, bool force = false);
} // namespace flipctl
