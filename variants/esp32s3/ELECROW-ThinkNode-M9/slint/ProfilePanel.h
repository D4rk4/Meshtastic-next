#pragma once
#include "../FlipCtl.h"
#include "ListFrame.h"
#include "ProfileArt.h"
#include <algorithm>
#include <array>
#include <span>

namespace flipctl
{
enum class ProfilePage : uint8_t { Broker, Server, MapReport, Slots, Route, Radio, Modem, Position, Fields, Wifi };
namespace profile_ui
{
using namespace icons;
enum class Field : uint8_t {
    Enabled,
    Server,
    Routes,
    Encryption,
    TLS,
    Proxy,
    MapReport,
    Host,
    Port,
    User,
    Password,
    Clear,
    Root,
    Defaults,
    Report,
    Location,
    MapBits,
    MapInterval,
    Json,
    Uplink,
    Downlink,
    ChannelBits,
    Hops,
    Power,
    Preset,
    Modem,
    Bandwidth,
    Spread,
    Coding,
    Boost,
    Ignore,
    Consent,
    Smart,
    Distance,
    Minimum,
    Broadcast,
    GpsInterval,
    Gps,
    Fields,
    Altitude,
    Msl,
    Geoid,
    Dop,
    HDop,
    Satellites,
    Sequence,
    Timestamp,
    Heading,
    Speed,
    WifiScan,
    WifiMethod,
    WifiSsid,
    WifiInner,
    WifiUser,
    WifiIdentity,
    WifiDomain,
    WifiIgnoreServerCertificate,
    WifiPassword,
    WifiCa,
    Apply
};
struct Row {
    Field field;
    const char *label;
    Icon icon;
};
inline constexpr Row save{Field::Apply, "Apply", Check};
inline constexpr Row broker[] = {{Field::Enabled, "MQTT", profile_art::Cloud},
                                 {Field::Server, "Broker settings", Node},
                                 {Field::Routes, "Channel routing", profile_art::Hops},
                                 {Field::Encryption, "Payload encryption", Lock},
                                 {Field::TLS, "TLS", icons::Key},
                                 {Field::Proxy, "Client proxy", Bluetooth},
                                 {Field::MapReport, "MQTT map", profile_art::Pin},
                                 {Field::Json, "JSON", Info},
                                 save};
inline constexpr Row server[] = {{Field::Host, "Broker", profile_art::Cloud},
                                 {Field::Port, "Port", Channel},
                                 {Field::User, "Username", Owner},
                                 {Field::Password, "Password", Lock},
                                 {Field::Clear, "Clear password", Remove},
                                 {Field::Root, "Root topic", Folder},
                                 {Field::Defaults, "Default broker", Restart},
                                 save};
inline constexpr Row reporting[] = {{Field::Report, "MQTT map", profile_art::Cloud},
                                    {Field::Location, "Share location", profile_art::Pin},
                                    {Field::MapBits, "Precision", profile_art::Ruler},
                                    {Field::MapInterval, "Interval, s", profile_art::Clock},
                                    save};
inline constexpr Row route[] = {{Field::Uplink, "Uplink", profile_art::Upload},
                                {Field::Downlink, "Downlink", profile_art::Download},
                                {Field::ChannelBits, "Location precision", profile_art::Pin},
                                save};
inline constexpr Row radio[] = {{Field::Hops, "Hop limit", profile_art::Hops},
                                {Field::Power, "TX power", Power},
                                {Field::Preset, "Radio mode", Channel},
                                {Field::Modem, "Manual radio", Detector},
                                {Field::Ignore, "Ignore MQTT", profile_art::Cloud},
                                {Field::Consent, "OK to MQTT", Check},
                                save};
inline constexpr Row modem[] = {{Field::Bandwidth, "Bandwidth", Statistics},
                                {Field::Spread, "Spreading factor", Detector},
                                {Field::Coding, "Coding rate", Role},
                                {Field::Boost, "RX boost", Scanner},
                                save};
inline constexpr Row position[] = {{Field::Smart, "Smart beacon", profile_art::Pin},
                                   {Field::Distance, "Movement, m", profile_art::Ruler},
                                   {Field::Minimum, "Min interval, s", profile_art::Clock},
                                   {Field::Broadcast, "Broadcast, s", Channel},
                                   {Field::GpsInterval, "GPS update, s", Map},
                                   {Field::Gps, "GPS mode", Detector},
                                   {Field::Fields, "Position fields", Log},
                                   save};
inline constexpr Row fields[] = {{Field::Altitude, "Altitude", Peak},
                                 {Field::Msl, "Altitude MSL", Map},
                                 {Field::Geoid, "Geoidal separation", profile_art::Ruler},
                                 {Field::Dop, "DOP", Statistics},
                                 {Field::HDop, "HVDOP", Detector},
                                 {Field::Satellites, "Satellites", Channel},
                                 {Field::Sequence, "Sequence", Log},
                                 {Field::Timestamp, "Timestamp", profile_art::Clock},
                                 {Field::Heading, "Heading", profile_art::Pin},
                                 {Field::Speed, "Speed", Speed},
                                 save};
inline constexpr Row wifiOpen[] = {{Field::WifiScan, "Scan networks", Wifi},
                                   {Field::WifiMethod, "Network type", Detector},
                                   {Field::WifiSsid, "Network name", Node},
                                   save};
inline constexpr Row wifiPersonal[] = {{Field::WifiScan, "Scan networks", Wifi},
                                       {Field::WifiMethod, "Network type", Detector},
                                       {Field::WifiSsid, "Network name", Node},
                                       {Field::WifiPassword, "Password", Lock},
                                       save};
inline constexpr Row wifiPeap[] = {{Field::WifiScan, "Scan networks", Wifi},
                                   {Field::WifiMethod, "Network type", Detector},
                                   {Field::WifiSsid, "Network name", Node},
                                   {Field::WifiUser, "Username", Owner},
                                   {Field::WifiIdentity, "Outer identity", Owner},
                                   {Field::WifiDomain, "Server DNS name", Node},
                                   {Field::WifiIgnoreServerCertificate, "Ignore server certificate", Info},
                                   {Field::WifiPassword, "Password", Lock},
                                   {Field::WifiCa, "CA certificate", icons::Key},
                                   save};
inline constexpr Row wifiTtls[] = {{Field::WifiScan, "Scan networks", Wifi},
                                   {Field::WifiMethod, "Network type", Detector},
                                   {Field::WifiSsid, "Network name", Node},
                                   {Field::WifiInner, "TTLS inner method", Detector},
                                   {Field::WifiUser, "Username", Owner},
                                   {Field::WifiIdentity, "Outer identity", Owner},
                                   {Field::WifiDomain, "Server DNS name", Node},
                                   {Field::WifiIgnoreServerCertificate, "Ignore server certificate", Info},
                                   {Field::WifiPassword, "Password", Lock},
                                   {Field::WifiCa, "CA certificate", icons::Key},
                                   save};

inline bool decimal(std::string_view text, uint32_t &out)
{
    if (text.empty() || text.size() > 10)
        return false;
    uint32_t v = 0;
    for (char c : text) {
        if (c < '0' || c > '9' || v > (UINT32_MAX - unsigned(c - '0')) / 10)
            return false;
        v = v * 10 + unsigned(c - '0');
    }
    out = v;
    return true;
}
inline void eraseSecret(std::string &text)
{
    volatile char *ptr = text.data();
    for (size_t i = 0; i < text.size(); ++i)
        ptr[i] = 0;
    text.clear();
}
} // namespace profile_ui

class ProfilePanel
{
    using Page = ProfilePage;
    using F = profile_ui::Field;
    using Row = profile_ui::Row;
    using Scene = profile_art::Scene;
    enum class Mode : uint8_t { List, Edit, Verify, Discard, Saved, Scan };
    Mesh &mesh;
    Page page;
    Mode mode = Mode::List;
    unsigned index = 0, slot = 0;
    bool viaBroker = false, dirty = false, clearPassword = false;
    const char *feedback = nullptr;
    Editor input;
    std::string password;
    MqttProfile mqtt, original;
    WifiProfile wifi, initialWifi;
    unsigned scanIndex = 0;
    mutable bool scanPending = false;
    ChannelRoute route;
    RadioProfile radio, initialRadio;
    PositionProfile position, initialPosition;
    ChannelRoute initialRoute;
    std::string channelName;
    unsigned warningIndex = 0;
    std::array<const char *, 4> warnings{};
    unsigned warningCount = 0;
    bool initialGpsMissing = false;
    unsigned limit = 0, up = 0, down = 0, slots = 0;
    std::array<unsigned, 8> numbers{};
    std::array<ChannelRoute, 8> routes{};
    mutable uint32_t painted = 0;
    mutable bool moving = false, forward = false, reverse = false;
    mutable Scene scene = Scene::Broker;

    const char *tr(const char *s) const { return trStatic(mesh.uiLanguage(), s); }
    const char *toggle(bool state) const { return tr(state ? "On" : "Off"); }
    bool blocked() const { return mesh.screenLocked() || mesh.redacted() || mesh.pairing() || mesh.status().locked; }
    bool isMqtt() const { return page == Page::Broker || page == Page::Server || page == Page::MapReport; }
    bool isRadio() const { return page == Page::Radio || page == Page::Modem; }
    bool isPosition() const { return page == Page::Position || page == Page::Fields; }
    bool isWifi() const { return page == Page::Wifi; }
    bool restart() const
    {
        return isMqtt() || isWifi() || page == Page::Route || (isPosition() && initialGpsMissing && position.gpsMode == 1);
    }
    void readChannels()
    {
        up = down = slots = 0;
        for (unsigned i = 0; i < 8; i++) {
            if (!mesh.channelName(i))
                continue;
            numbers[slots++] = i;
            routes[i] = mesh.channelRoute(i);
            up += routes[i].uplink;
            down += routes[i].downlink;
        }
    }
    void openRoute(unsigned id)
    {
        slot = id;
        limit = mesh.channelPrecisionLimit(slot);
        route = initialRoute = mesh.channelRoute(slot);
        channelName = mesh.channelName(slot) ? mesh.channelName(slot) : "";
        page = Page::Route;
        index = 0;
    }
    std::span<const Row> items() const
    {
        switch (page) {
        case Page::Broker:
            return profile_ui::broker;
        case Page::Server:
            return profile_ui::server;
        case Page::MapReport:
            return profile_ui::reporting;
        case Page::Route:
            return profile_ui::route;
        case Page::Radio:
            return profile_ui::radio;
        case Page::Modem:
            return profile_ui::modem;
        case Page::Position:
            return profile_ui::position;
        case Page::Fields:
            return profile_ui::fields;
        case Page::Wifi:
            if (wifi.method == WifiProfile::Method::Open)
                return profile_ui::wifiOpen;
            if (wifi.method == WifiProfile::Method::Personal)
                return profile_ui::wifiPersonal;
            return wifi.method == WifiProfile::Method::Peap ? std::span<const Row>(profile_ui::wifiPeap)
                                                            : std::span<const Row>(profile_ui::wifiTtls);
        default:
            return {};
        }
    }
    unsigned count() const { return page == Page::Slots ? slots : items().size(); }
    const char *title() const
    {
        constexpr const char *names[] = {"MQTT settings",   "Broker settings", "MQTT map",     "Channel routing",
                                         "MQTT channel",    "LoRa options",    "Manual radio", "Smart Position",
                                         "Position fields", "Wi-Fi settings"};
        return tr(names[unsigned(page)]);
    }
    static bool isFlag(F f) { return f >= F::Altitude && f <= F::Speed; }
    static unsigned mask(F f) { return 1u << (unsigned(f) - unsigned(F::Altitude)); }
    static unsigned maxBytes(F f)
    {
        switch (f) {
        case F::Host:
        case F::User:
            return 63;
        case F::Password:
        case F::Root:
            return 31;
        case F::WifiUser:
            return wifi_profile::usernameBytes;
        case F::WifiSsid:
            return wifi_profile::ssidBytes;
        case F::WifiIdentity:
            return wifi_profile::identityBytes;
        case F::WifiDomain:
            return wifi_profile::domainBytes;
        case F::WifiPassword:
            return wifi_profile::passwordBytes;
        default:
            return 10;
        }
    }
    static bool isText(F f)
    {
        return f == F::Host || f == F::User || f == F::Password || f == F::Root || f == F::WifiSsid || f == F::WifiUser ||
               f == F::WifiIdentity || f == F::WifiDomain || f == F::WifiPassword;
    }
    std::string number(F f) const
    {
        switch (f) {
        case F::Port:
            return std::to_string(mqtt.port);
        case F::MapBits:
            return std::to_string(mqtt.precision);
        case F::MapInterval:
            return std::to_string(mqtt.interval);
        case F::ChannelBits:
            return std::to_string(route.precision);
        case F::Hops:
            return std::to_string(radio.hopLimit);
        case F::Power:
            return std::to_string(radio.txPower);
        case F::Distance:
            return std::to_string(position.smartDistance);
        case F::Minimum:
            return std::to_string(position.smartInterval);
        case F::Broadcast:
            return std::to_string(position.broadcastInterval);
        case F::GpsInterval:
            return std::to_string(position.gpsInterval);
        default:
            return {};
        }
    }
    static std::string directions(const ChannelRoute &c)
    {
        return c.uplink ? c.downlink ? "UP + DN" : "UP" : c.downlink ? "DN" : "--";
    }
    std::string value(F f) const
    {
        if (isFlag(f))
            return toggle(position.flags & mask(f));
        switch (f) {
        case F::Json:
            return tr("Unavailable");
        case F::Enabled:
            return toggle(mqtt.enabled);
        case F::Server:
        case F::Defaults:
            return ">";
        case F::Routes:
            return std::to_string(up) + " UP / " + std::to_string(down) + " DN";
        case F::TLS:
            return toggle(mqtt.tls);
        case F::Encryption:
            return toggle(mqtt.encryption);
        case F::Proxy:
            return toggle(mqtt.proxy);
        case F::MapReport:
            return std::string(toggle(mqtt.report)) + " >";
        case F::Host:
            return mqtt.host.empty() ? tr("Default") : mqtt.host;
        case F::Port:
            return mqtt.port ? number(f) : std::to_string(mqtt_profile::effectivePort(mqtt)) + " / " + tr("Auto");
        case F::User:
            return mqtt.user.empty() ? "--" : mqtt.user;
        case F::Root:
            return mqtt.root.empty() ? "msh" : mqtt.root;
        case F::Password:
            return clearPassword ? tr("None") : !password.empty() ? tr("New") : mqtt.hasPassword ? tr("Hidden") : "--";
        case F::WifiScan:
            return ">";
        case F::WifiMethod:
            return wifi.method == WifiProfile::Method::Open       ? tr("Open network")
                   : wifi.method == WifiProfile::Method::Personal ? tr("Personal")
                   : wifi.method == WifiProfile::Method::Peap     ? "PEAP"
                                                                  : "TTLS";
        case F::WifiSsid:
            return wifi.ssid.empty() ? "--" : wifi.ssid;
        case F::WifiInner: {
            constexpr const char *names[] = {"MSCHAPv2", "PAP", "CHAP", "MSCHAP"};
            const auto i = unsigned(wifi.method) - unsigned(WifiProfile::Method::TtlsMschapv2);
            return i < std::size(names) ? names[i] : "--";
        }
        case F::WifiUser:
            return wifi.username.empty() ? "--" : wifi.username;
        case F::WifiIdentity:
            return wifi.identity.empty() ? tr("Use username") : wifi.identity;
        case F::WifiDomain:
            return wifi.domain.empty() ? "--" : wifi.domain;
        case F::WifiIgnoreServerCertificate:
            return toggle(wifi.ignoreServerCertificate);
        case F::WifiPassword:
            return !password.empty() ? tr("New") : wifi_profile::needsPassword(wifi, initialWifi) ? tr("Required") : tr("Hidden");
        case F::WifiCa: {
            constexpr const char *names[] = {"Built-in bundle", "Saved CA", "SD /wifi-ca.pem"};
            const auto i = unsigned(wifi.ca);
            return i < std::size(names) ? tr(names[i]) : tr("Unavailable");
        }
        case F::Clear:
            return toggle(clearPassword);
        case F::Report:
            return toggle(mqtt.report);
        case F::Location:
            return toggle(mqtt.location);
        case F::MapBits:
            return mqtt.precision ? number(f) + " bit" : "14 / " + std::string(tr("Auto"));
        case F::MapInterval:
            return mqtt.interval ? number(f) : "3600";
        case F::ChannelBits:
            return route.precision ? number(f) + " bit" : tr("Off");
        case F::Uplink:
            return toggle(route.uplink);
        case F::Downlink:
            return toggle(route.downlink);
        case F::Power:
            return radio.txPower ? number(f) + " dBm" : tr("Auto");
        case F::Preset:
            return tr(radio.usePreset ? "Preset" : "Manual");
        case F::Modem:
            return radio.usePreset ? tr("Off") : ">";
        case F::Bandwidth:
            return radio.bandwidth == 62 ? "62.5 kHz" : std::to_string(radio.bandwidth) + " kHz";
        case F::Spread:
            return "SF" + std::to_string(radio.spreadFactor);
        case F::Coding:
            return "4/" + std::to_string(radio.codingRate);
        case F::Boost:
            return radio.boostedSupported ? toggle(radio.boostedGain) : tr("Unavailable");
        case F::Ignore:
            return toggle(radio.ignoreMqtt);
        case F::Consent:
            return toggle(radio.configOkToMqtt);
        case F::Smart:
            return toggle(position.smartEnabled);
        case F::Gps:
            return position.gpsMode == 2 ? tr("Unavailable") : toggle(position.gpsMode == 1);
        case F::Fields:
            return ">";
        case F::Apply:
            return dirty ? "*" : "--";
        default: {
            auto n = number(f);
            return n == "0" ? tr("Auto") : n;
        }
        }
    }
    void invalidate() { feedback = "Check settings"; }
    void endEdit()
    {
        profile_ui::eraseSecret(input.text);
        input.cursor = 0;
        mode = Mode::List;
    }
    bool assignNumber(F f, uint32_t v)
    {
        switch (f) {
        case F::Port:
            if (v > 65535)
                return false;
            mqtt.port = uint16_t(v);
            break;
        case F::ChannelBits:
            if (v > limit)
                return false;
            route.precision = v;
            break;
        case F::MapBits:
            if (v && (v < 12 || v > 15))
                return false;
            mqtt.precision = v;
            break;
        case F::MapInterval:
            if (v && (v < mqtt_profile::minInterval || v > mqtt_profile::maxInterval))
                return false;
            mqtt.interval = v;
            break;
        case F::Hops:
            if (v > 7)
                return false;
            radio.hopLimit = v;
            break;
        case F::Power:
            if (v && (v > unsigned(radio.maxPower) || int32_t(v) < radio.minPower))
                return false;
            radio.txPower = v;
            break;
        case F::Distance:
            position.smartDistance = v;
            break;
        case F::Minimum:
            if (v && v < position.minSmartInterval)
                return false;
            position.smartInterval = v;
            break;
        case F::Broadcast:
            if (v && v < position.minBroadcastInterval)
                return false;
            position.broadcastInterval = v;
            break;
        case F::GpsInterval:
            position.gpsInterval = v;
            break;
        default:
            return false;
        }
        return true;
    }
    void edit(Key k)
    {
        const auto f = items()[index].field;
        if (k.code == Escape)
            return endEdit();
        if (k.code == Enter) {
            const auto &s = input.text;
            if (f == F::Host) {
                if (!mqtt_profile::host(s))
                    return invalidate();
                if (!mqtt_profile::sameHost(s, mqtt.host))
                    mqtt.useDefaultAccount = false;
                mqtt.host = s;
            } else if (f == F::User) {
                if (s != mqtt.user)
                    mqtt.useDefaultAccount = false;
                mqtt.user = s;
            } else if (f == F::Root) {
                if (s.find_first_of("+#") != s.npos)
                    return invalidate();
                mqtt.root = s;
            } else if (f == F::Password) {
                if (s.empty())
                    return endEdit();
                profile_ui::eraseSecret(password);
                password.assign(s);
                mqtt.useDefaultAccount = false;
                clearPassword = false;
            } else if (f == F::WifiSsid || f == F::WifiUser || f == F::WifiIdentity || f == F::WifiDomain) {
                auto &target = f == F::WifiSsid       ? wifi.ssid
                               : f == F::WifiUser     ? wifi.username
                               : f == F::WifiIdentity ? wifi.identity
                                                      : wifi.domain;
                if (target != s) {
                    profile_ui::eraseSecret(password);
                    target = s;
                }
            } else if (f == F::WifiPassword) {
                if (s.empty())
                    return endEdit();
                profile_ui::eraseSecret(password);
                password.assign(s);
            } else {
                uint32_t parsed;
                const bool negative = f == F::Power && !s.empty() && s.front() == '-';
                if (!profile_ui::decimal(std::string_view(s).substr(negative), parsed) || parsed > INT32_MAX)
                    return invalidate();
                if (negative) {
                    if (!parsed || -int32_t(parsed) < radio.minPower)
                        return invalidate();
                    radio.txPower = -int32_t(parsed);
                } else if (!assignNumber(f, parsed))
                    return invalidate();
            }
            return endEdit();
        }
        if (k.code == Left)
            input.left();
        else if (k.code == Right)
            input.right();
        else if (k.code == Backspace) {
            if (k.held) {
                profile_ui::eraseSecret(input.text);
                input.cursor = 0;
            } else if (f == F::WifiPassword && input.cursor) {
                const auto pos = input.cursor - 1;
                for (auto i = pos; i + 1 < input.text.size(); ++i)
                    input.text[i] = input.text[i + 1];
                volatile char *bytes = input.text.data();
                bytes[input.text.size() - 1] = 0;
                input.text.pop_back();
                input.cursor = pos;
            } else
                input.erase();
        } else if (k.code >= 32 && k.code <= 126 &&
                   (isText(f) || (k.code >= '0' && k.code <= '9') || (f == F::Power && k.code == '-' && !input.cursor))) {
            if (input.text.size() < maxBytes(f))
                input.insert(std::string(1, char(k.code)));
            else
                feedback = "Message too long";
        }
    }
    void navigate(Page next, unsigned row = 0)
    {
        page = next;
        index = row;
        mode = Mode::List;
        feedback = nullptr;
    }
    bool leave()
    {
        switch (page) {
        case Page::Server:
            navigate(Page::Broker, 1);
            return true;
        case Page::MapReport:
            navigate(Page::Broker, 6);
            return true;
        case Page::Slots:
            navigate(Page::Broker, 2);
            return true;
        case Page::Modem:
            navigate(Page::Radio, 3);
            return true;
        case Page::Fields:
            navigate(Page::Position, 6);
            return true;
        default:
            break;
        }
        if (dirty) {
            mode = Mode::Discard;
            return true;
        }
        if (page == Page::Route && viaBroker) {
            unsigned row = 0;
            while (row < slots && numbers[row] != slot)
                ++row;
            navigate(Page::Slots, row < slots ? row : 0);
            return true;
        }
        return false;
    }
    void updateDirty()
    {
        if (isMqtt())
            dirty = mqtt != original || !password.empty() || clearPassword;
        else if (isWifi())
            dirty = wifi != initialWifi || !password.empty();
        else if (page == Page::Route)
            dirty = route != initialRoute;
        else if (isRadio())
            dirty = !radio_profile::sameRadio(initialRadio, radio);
        else if (isPosition())
            dirty = !radio_profile::samePosition(initialPosition, position);
    }
    void verify()
    {
        if (!dirty) {
            feedback = "No changes";
            return;
        }
        if (isMqtt()) {
            if (mqtt.report && !mqtt.location && (!original.report || original.location)) {
                feedback = "Share location";
                return;
            }
            const auto error = mqtt_profile::validate(mqtt, original, password, clearPassword);
            using E = mqtt_profile::Error;
            if (error == E::PasswordChoice) {
                feedback = "Enter a new password or clear it for this broker.";
                return;
            }
            if (error == E::CredentialsNeedHost) {
                feedback = "Choose a broker first.";
                return;
            }
            if (error != E::None)
                return invalidate();
        }
        if (isWifi()) {
            const auto error = wifi_profile::validate(wifi, initialWifi, password);
            if (error != wifi_profile::Error::None) {
                feedback = error == wifi_profile::Error::Ssid               ? "Set network name first"
                           : error == wifi_profile::Error::PasswordRequired ? "Enter a new password"
                           : error == wifi_profile::Error::ActiveStoredCa   ? "Switch away from enterprise before replacing CA"
                                                                            : "Check settings";
                return;
            }
        }
        warningIndex = warningCount = 0;
        if (page == Page::Route)
            warnings[warningCount++] =
                route.uplink || route.downlink ? "This channel will bridge radio and MQTT. Apply?" : "Apply to this channel?";
        if (isRadio())
            warnings[warningCount++] = radio.configOkToMqtt ? "Channel data may be sent to the broker." : "Save radio changes?";
        if (isPosition())
            warnings[warningCount++] = "Changing these fields can share your position. Apply?";
        if (isMqtt()) {
            if (mqtt.report && mqtt.location)
                warnings[warningCount++] = "Map reports are public. Share your location?";
            if (!mqtt.encryption)
                warnings[warningCount++] = "Messages will be sent without channel encryption.";
            if (mqtt.tls && !mqtt.proxy)
                warnings[warningCount++] = "TLS does not verify the broker certificate. Apply?";
            if (!warningCount)
                warnings[warningCount++] = "Apply changes?";
        }
        if (isWifi())
            warnings[warningCount++] = wifi.method == WifiProfile::Method::Open ? "Open Wi-Fi does not encrypt traffic. Apply?"
                                       : wifi.ignoreServerCertificate           ? "Server certificate will not be checked. Apply?"
                                                                                : "Save Wi-Fi settings?";
        mode = Mode::Verify;
    }
    void submit()
    {
        if ((isMqtt() && mesh.mqttProfile() != original) ||
            (isWifi() && (mesh.wifiProfile() != initialWifi ||
                          wifi_profile::validate(wifi, initialWifi, password) != wifi_profile::Error::None)) ||
            (page == Page::Route && (!mesh.channelName(slot) || mesh.channelName(slot) != channelName ||
                                     mesh.channelPrecisionLimit(slot) != limit || mesh.channelRoute(slot) != initialRoute))) {
            mode = Mode::List;
            feedback = "Check settings";
            return;
        }
        auto wifiRequest = wifi;
        if (!wifi_profile::enterprise(wifiRequest.method)) {
            wifiRequest.username.clear();
            wifiRequest.identity.clear();
            wifiRequest.domain.clear();
            wifiRequest.ca = WifiProfile::Ca::Builtin;
            wifiRequest.ignoreServerCertificate = false;
        }
        if (wifiRequest.method == WifiProfile::Method::Open)
            wifiRequest.hasPassword = false;
        const bool ok = isMqtt()       ? mesh.saveMqtt(mqtt, password, clearPassword)
                        : isWifi()     ? mesh.saveWifi(wifiRequest, password)
                        : isRadio()    ? mesh.saveRadio(radio)
                        : isPosition() ? mesh.savePosition(position)
                                       : mesh.saveRoute(slot, route);
        if (ok) {
            profile_ui::eraseSecret(password);
            dirty = false;
            mode = Mode::Saved;
        } else {
            mode = Mode::List;
            feedback = "Not saved / check value";
        }
    }
    void select(F f)
    {
        if (isFlag(f)) {
            position.flags ^= mask(f);
            if (f == F::Altitude && !(position.flags & 1))
                position.flags &= ~6u;
            if ((f == F::Msl || f == F::Geoid) && (position.flags & mask(f)))
                position.flags |= 1;
            if (f == F::Dop && !(position.flags & 8))
                position.flags &= ~16u;
            if (f == F::HDop && (position.flags & 16))
                position.flags |= 8;
            return;
        }
        switch (f) {
        case F::Apply:
            return verify();
        case F::Json:
            feedback = "Unavailable";
            return;
        case F::Server:
            return navigate(Page::Server);
        case F::Routes:
            if (dirty) {
                feedback = "Apply MQTT first";
                return;
            }
            if (!slots) {
                feedback = "No active channels";
                return;
            }
            return navigate(Page::Slots);
        case F::MapReport:
            return navigate(Page::MapReport);
        case F::Fields:
            return navigate(Page::Fields);
        case F::Modem:
            if (radio.usePreset) {
                feedback = "Radio mode";
                return;
            }
            return navigate(Page::Modem);
        case F::Defaults:
            profile_ui::eraseSecret(password);
            clearPassword = false;
            mqtt = mesh.brokerDefaults();
            break;
        case F::WifiScan:
            if (!mesh.startWifiScan()) {
                feedback = "Wi-Fi scan unavailable";
                return;
            }
            scanIndex = 0;
            scanPending = true;
            mode = Mode::Scan;
            return;
        case F::WifiMethod:
            profile_ui::eraseSecret(password);
            wifi.method = wifi.method == WifiProfile::Method::Open       ? WifiProfile::Method::Personal
                          : wifi.method == WifiProfile::Method::Personal ? WifiProfile::Method::Peap
                          : wifi.method == WifiProfile::Method::Peap     ? WifiProfile::Method::TtlsMschapv2
                                                                         : WifiProfile::Method::Open;
            break;
        case F::WifiInner:
            profile_ui::eraseSecret(password);
            wifi.method = wifi.method == WifiProfile::Method::TtlsMschap ? WifiProfile::Method::TtlsMschapv2
                                                                         : WifiProfile::Method(unsigned(wifi.method) + 1);
            break;
        case F::WifiCa:
            profile_ui::eraseSecret(password);
            wifi.ca = WifiProfile::Ca((unsigned(wifi.ca) + 1) % 3);
            break;
        case F::WifiIgnoreServerCertificate:
            wifi.ignoreServerCertificate = !wifi.ignoreServerCertificate;
            break;
        case F::Enabled:
            mqtt.enabled = !mqtt.enabled;
            break;
        case F::TLS:
            mqtt.tls = !mqtt.tls;
            break;
        case F::Encryption:
            mqtt.encryption = !mqtt.encryption;
            break;
        case F::Proxy:
            mqtt.proxy = !mqtt.proxy;
            mqtt.useDefaultAccount = false;
            break;
        case F::Report:
            mqtt.report = !mqtt.report;
            if (!mqtt.report)
                mqtt.location = false;
            break;
        case F::Location:
            mqtt.location = !mqtt.location;
            if (mqtt.location)
                mqtt.report = true;
            break;
        case F::Clear:
            mqtt.useDefaultAccount = false;
            profile_ui::eraseSecret(password);
            clearPassword = !clearPassword;
            break;
        case F::Uplink:
            route.uplink = !route.uplink;
            break;
        case F::Downlink:
            route.downlink = !route.downlink;
            break;
        case F::Preset:
            radio.usePreset = !radio.usePreset;
            break;
        case F::Ignore:
            radio.ignoreMqtt = !radio.ignoreMqtt;
            break;
        case F::Consent:
            radio.configOkToMqtt = !radio.configOkToMqtt;
            break;
        case F::Boost:
            if (!radio.boostedSupported) {
                feedback = "Unavailable";
                return;
            }
            radio.boostedGain = !radio.boostedGain;
            break;
        case F::Bandwidth:
            radio.bandwidth = radio.bandwidth == 62 ? 125 : radio.bandwidth == 125 ? 250 : radio.bandwidth == 250 ? 500 : 62;
            break;
        case F::Spread:
            radio.spreadFactor = radio.spreadFactor >= 12 ? 5 : radio.spreadFactor + 1;
            break;
        case F::Coding:
            radio.codingRate = radio.codingRate >= 8 ? 4 : radio.codingRate + 1;
            break;
        case F::Smart:
            position.smartEnabled = !position.smartEnabled;
            break;
        case F::Gps:
            if (position.fixed) {
                feedback = "Fixed position";
                return;
            }
            position.gpsMode = position.gpsMode == 1 ? 0 : 1;
            break;
        default:
            input.set(f == F::Password || f == F::WifiPassword ? ""
                      : f == F::WifiSsid                       ? wifi.ssid
                      : f == F::WifiUser                       ? wifi.username
                      : f == F::WifiIdentity                   ? wifi.identity
                      : f == F::WifiDomain                     ? wifi.domain
                      : isText(f)                              ? (f == F::Host   ? mqtt.host
                                                                  : f == F::Root ? mqtt.root
                                                                                 : mqtt.user)
                                                               : number(f));
            input.text.reserve(maxBytes(f) + 1);
            mode = Mode::Edit;
            return;
        }
    }
    WifiScanResult scanResults() const
    {
        auto result = mesh.wifiScanResult();
        auto &networks = result.networks;
        networks.erase(std::remove_if(networks.begin(), networks.end(),
                                      [](const WifiAccessPoint &ap) {
                                          return !radio_settings::text(ap.ssid, wifi_profile::ssidBytes) ||
                                                 ap.method > WifiProfile::Method::Personal;
                                      }),
                       networks.end());
        if (networks.size() > 24)
            networks.resize(24);
        return result;
    }
    void chooseNetwork(const WifiAccessPoint &ap)
    {
        const bool same = ap.ssid == wifi.ssid;
        auto method = ap.method;
        if (wifi_profile::enterprise(method))
            method = same && wifi_profile::enterprise(wifi.method) ? wifi.method : WifiProfile::Method::Peap;
        if (!same || method != wifi.method)
            profile_ui::eraseSecret(password);
        wifi.ssid = ap.ssid;
        wifi.method = method;
    }
#include "ProfileView.inc"
  public:
    ProfilePanel(Mesh &m, Page start, unsigned channel = 0) : mesh(m), page(start)
    {
        if (start == Page::Broker) {
            original = mqtt = m.mqttProfile();
            readChannels();
        } else if (start == Page::Route)
            openRoute(channel);
        else if (start == Page::Position) {
            position = initialPosition = m.positionProfile();
            initialGpsMissing = !position.gpsAvailable && position.gpsMode != 1;
        } else if (start == Page::Wifi) {
            wifi = initialWifi = m.wifiProfile();
            if (wifi.ssid.empty())
                wifi.method = WifiProfile::Method::Personal;
        } else
            radio = initialRadio = m.radioProfile();
    }
    ~ProfilePanel()
    {
        if (mode == Mode::Scan)
            mesh.stopWifiScan();
        profile_ui::eraseSecret(input.text);
        profile_ui::eraseSecret(password);
    }
    ProfilePanel(const ProfilePanel &) = delete;
    bool key(Key k)
    {
        if (blocked())
            return false;
        feedback = nullptr;
        if (mode == Mode::Scan) {
            if (k.code == Escape || k.code == Left) {
                mesh.stopWifiScan();
                mode = Mode::List;
                return true;
            }
            const auto result = scanResults();
            const auto n = result.networks.size();
            if (result.state != WifiScanResult::State::Ready || !n)
                return true;
            if (scanIndex >= n)
                scanIndex = n - 1;
            if (k.code == Up || k.code == Down)
                scanIndex = (scanIndex + (k.code == Up ? n - 1 : 1)) % n;
            else if (k.code == Enter || k.code == Right) {
                chooseNetwork(result.networks[scanIndex]);
                mesh.stopWifiScan();
                mode = Mode::List;
                index = 0;
                updateDirty();
            }
            return true;
        }
        if (mode == Mode::Edit) {
            edit(k);
            updateDirty();
            return true;
        }
        if (mode == Mode::Saved)
            return false;
        if (mode == Mode::Discard || mode == Mode::Verify) {
            if (k.code == Escape || k.code == Left)
                mode = Mode::List;
            else if (k.code == Enter) {
                if (mode == Mode::Verify && warningIndex + 1 < warningCount)
                    ++warningIndex;
                else if (k.held) {
                    if (mode == Mode::Discard)
                        return false;
                    submit();
                }
            }
            return true;
        }
        if (k.code == Escape || k.code == Left)
            return leave();
        const auto n = count();
        if (!n)
            return false;
        if (k.code == Up || k.code == Down)
            index = (index + (k.code == Up ? n - 1 : 1)) % n;
        else if (k.code == Enter || k.code == Right) {
            if (page == Page::Slots) {
                viaBroker = true;
                openRoute(numbers[index]);
            } else if (k.held && k.code == Enter)
                verify();
            else
                select(items()[index].field);
            if (mode == Mode::List)
                updateDirty();
        }
        return true;
    }
    void draw(slint::ListFrame &p) const { drawProfile(p); }
    bool scanDue(uint32_t now) const { return mode == Mode::Scan && scanPending && now - painted >= 500; }
    bool animate(uint32_t now) const { return mode == Mode::List && moving && now - painted >= 200; }
    void paint(Raster &r) const
    {
        if (mode != Mode::List || feedback)
            return;
        painted = ticks();
        profile_art::Picture{}.paint(r, scene, moving ? (painted / 200) % 12 : 0, forward, reverse);
    }
};
} // namespace flipctl
