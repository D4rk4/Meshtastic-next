#pragma once
#include "../FlipCtl.h"
#include "DevicePanel.h"
#include "InvitePanel.h"
#include "ListFrame.h"
#include "ProfilePanel.h"
#include "Share.h"
#include <algorithm>
#include <memory>
#include <span>

namespace flipctl
{
namespace setup_detail
{
enum class Group { Main, Owner, Radio, Network, Slots, Channel, Security, Display, Storage, Power };
enum class Mode {
    List,
    Edit,
    Pick,
    Verify,
    NewPin,
    RepeatPin,
    Confirm,
    Transfer,
    Importing,
    Status,
    Qr,
    Address,
    AddressEdit,
    AddressConfirm
};
struct Item {
    Icon icon;
    const char *label;
    Pref pref = Pref::Count;
    Group group = Group::Main;
    DeviceOp action = DeviceOp::Reboot;
    const char *warning = nullptr;
};
} // namespace setup_detail
class Setup
{
    using Group = setup_detail::Group;
    using Mode = setup_detail::Mode;
    using Item = setup_detail::Item;
    static constexpr Item menu[] = {{icons::Owner, "Owner", Pref::Count, Group::Owner},
                                    {icons::Detector, "LoRa radio", Pref::Count, Group::Radio},
                                    {icons::Channel, "Channels", Pref::Count, Group::Slots},
                                    {icons::Wifi, "Wi-Fi and MQTT", Pref::Count, Group::Network},
                                    {profile_art::Pin, "Smart Position", Pref::Count, Group::Main, DeviceOp::SmartProfile},
                                    {icons::Lock, "PIN and locks", Pref::Count, Group::Security},
                                    {icons::Screen, "Display and sound", Pref::Count, Group::Display},
                                    {icons::Folder, "Storage", Pref::Count, Group::Storage},
                                    {icons::Power, "Power and reset", Pref::Count, Group::Power}};
    static constexpr Item owner[] = {{icons::Owner, "Short name", Pref::ShortName},
                                     {icons::Keyboard, "Long name", Pref::LongName},
                                     {icons::Owner, "My contact QR", Pref::Count, Group::Main, DeviceOp::ShareContact}};
    static constexpr Item radio[] = {{icons::Map, "Region", Pref::Region},
                                     {icons::Speed, "Modem preset", Pref::Preset},
                                     {icons::Channel, "Frequency slot", Pref::Slot},
                                     {icons::Detector, "Transmit", Pref::Tx},
                                     {profile_art::Hops, "LoRa options", Pref::Count, Group::Main, DeviceOp::RadioProfileMenu}};
    static constexpr Item network[] = {
        {icons::Wifi, "Wi-Fi", Pref::Wifi},
        {icons::Wifi, "Wi-Fi settings", Pref::Count, Group::Main, DeviceOp::WifiEnterprise},
        {profile_art::Cloud, "MQTT", Pref::Mqtt, Group::Main, DeviceOp::BrokerProfile},
        {icons::Info, "Connection status", Pref::Count, Group::Main, DeviceOp::Connectivity},
        {icons::Bluetooth, "Bluetooth off", Pref::Count, Group::Main, DeviceOp::DisableBle, "Turn Bluetooth off and restart?"},
        {icons::Network, "Wi-Fi / IPv4", Pref::Count, Group::Main, DeviceOp::Address}};
    static constexpr Item channels[] = {
        {icons::Keyboard, "Name / create", Pref::ChannelName},
        {icons::Key, "Channel key", Pref::ChannelKey},
        {icons::Alert, "Mute alerts", Pref::ChannelMute},
        {icons::Remove, "Delete channel", Pref::ChannelDelete, Group::Main, DeviceOp::Reboot,
         "Delete this channel and its settings?"},
        {profile_art::Hops, "Channel routing", Pref::Count, Group::Main, DeviceOp::RoutingProfile},
        {icons::Channel, "Share channel", Pref::Count, Group::Main, DeviceOp::ShareChannel,
         "Show a QR with the channel key? This may reveal the primary key."},
        {icons::Key, "Generate key", Pref::Count, Group::Main, DeviceOp::GenerateKey,
         "Replace the channel key? Other devices must update it too."},
        {profile_art::Upload, "Share via mesh", Pref::Count, Group::Main, DeviceOp::InviteChannel}};
    static constexpr Item security[] = {
        {icons::Key, "Set new PIN"}, {icons::Lock, "Lock after sleep"}, {icons::Settings, "Protect settings"}};
    static constexpr Item appearance[] = {
        {icons::Keyboard, "Key backlight", Pref::Count, Group::Main, DeviceOp::Backlight},
        {icons::Map, "Language", Pref::Count, Group::Main, DeviceOp::Language},
        {icons::Theme, "Theme", Pref::Count, Group::Main, DeviceOp::Theme},
        {icons::Tone, "Ringtone", Pref::Count, Group::Main, DeviceOp::Ringtone},
        {icons::Alert, "Message banner", Pref::Count, Group::Main, DeviceOp::BannerAlert},
        {icons::Screen, "Screen timeout, s", Pref::Count, Group::Main, DeviceOp::TimeoutSeconds},
        {icons::Map, "Units", Pref::Count, Group::Main, DeviceOp::Units}};
    static constexpr Item storage[] = {
        {icons::Key, "Key backup", Pref::Count, Group::Main, DeviceOp::Backup,
         "Save identity keys to SD? The file is not encrypted. Keep it private."},
        {icons::Folder, "Restore keys", Pref::Count, Group::Main, DeviceOp::Restore,
         "Replace this identity from SD and restart? This changes the node identity."},
        {icons::Card, "Mount SD", Pref::Count, Group::Main, DeviceOp::Mount},
        {icons::Eject, "Eject SD", Pref::Count, Group::Main, DeviceOp::Eject, "Close files and eject the card?"},
        {icons::Chat, "Import MUI chats", Pref::Count, Group::Main, DeviceOp::Import,
         "Import local MUI history? Only the latest messages fit."},
        {icons::Chat, "History status", Pref::Count, Group::Main, DeviceOp::HistoryStatus},
        {profile_art::Upload, "Save UI profile", Pref::Count, Group::Main, DeviceOp::SaveUiProfile,
         "Save display and banner settings to /m9-ui.bin on SD? Replaces the old profile."},
        {profile_art::Download, "Load UI profile", Pref::Count, Group::Main, DeviceOp::LoadUiProfile,
         "Apply display and banner settings from microSD? Locks and keys stay unchanged."},
        {icons::Wifi, "Receive map", Pref::Count, Group::Main, DeviceOp::FileServer,
         "Allow an FTP upload to replace the SD map? Use only trusted Wi-Fi. FTP is unencrypted."},
        {icons::Role, "Repair SD", Pref::Count, Group::Main, DeviceOp::Repair,
         "Format an unreadable card? This can erase all files on the card."},
        {icons::Key, "Replace backup", Pref::Count, Group::Main, DeviceOp::RefreshBackup,
         "Replace the existing key backup? The file is unencrypted."}};
    static constexpr Item power[] = {
        {icons::Restart, "Restart", Pref::Count, Group::Main, DeviceOp::Reboot, "Restart the M9 now?"},
        {icons::Power, "Power off", Pref::Count, Group::Main, DeviceOp::Shutdown, "Shut down this device?"},
        {icons::Bluetooth, "BLE setup", Pref::Count, Group::Main, DeviceOp::Program,
         "Disable Wi-Fi, enable Bluetooth with a new pairing PIN and restart?"},
        {icons::Remove, "Reset config", Pref::Count, Group::Main, DeviceOp::ResetConfig,
         "Erase settings, channels, chats, nodes and waypoints? Keeps identity key."},
        {profile_art::Clock, "Power and clock", Pref::Count, Group::Main, DeviceOp::PowerPolicyMenu},
        {icons::Node, "Reset node list", Pref::Count, Group::Main, DeviceOp::ClearNodes, "Remove all other nodes?"},
        {icons::Chat, "Clear all chats", Pref::Count, Group::Main, DeviceOp::ClearChats, "Erase all chat history?"}};
    Mesh &mesh;
    std::unique_ptr<DevicePanel> devicePanel;
    std::unique_ptr<InvitePanel> invitePanel;
    bool receiving = false;
    void openInvite()
    {
        invitePanel.reset(new (std::nothrow) InvitePanel(mesh, slot, receiving));
        if (!invitePanel)
            feedback = "Not enough memory";
    }
    std::unique_ptr<ProfilePanel> profile;
    void openProfile(ProfilePage page)
    {
        profile.reset(new (std::nothrow) ProfilePanel(mesh, page, slot));
        if (!profile)
            feedback = "Not enough memory";
    }
    Group group = Group::Main;
    Mode mode = Mode::List;
    unsigned index = 0, slot = 0, parent = 0, option = 0;
    Editor input;
    ShareQr qr;
    uint32_t qrOpened = 0;
    std::string firstPin;
    const char *feedback = nullptr;
#include "ConnectionPanel.inc"

    std::span<const Item> items() const
    {
        switch (group) {
        case Group::Owner:
            return owner;
        case Group::Radio:
            return radio;
        case Group::Network:
            return network;
        case Group::Channel:
            return channels;
        case Group::Security:
            return security;
        case Group::Display:
            return appearance;
        case Group::Storage:
            return storage;
        case Group::Power:
            return power;
        default:
            return menu;
        }
    }

    bool pinMode() const { return mode == Mode::Verify || mode == Mode::NewPin || mode == Mode::RepeatPin; }
    static bool secret(Pref p) { return p == Pref::ChannelKey || p == Pref::Password; }
    static void wipe(std::string &text)
    {
        volatile char *p = text.data();
        for (size_t i = 0; i < text.size(); ++i)
            p[i] = 0;
        text.clear();
    }
    void clear()
    {
        wipe(input.text);
        input.cursor = 0;
        wipe(firstPin);
    }
    bool pickingLanguage() const { return mode == Mode::Pick && items()[index].action == DeviceOp::Language; }
    unsigned count() const
    {
        if (mode == Mode::Pick)
            return pickingLanguage() ? languages.size() : mesh.choices(items()[index].pref);
        return group == Group::Slots ? 8 : items().size();
    }
    void finish(bool ok, const char *success = "Saved")
    {
        feedback = ok ? success : "Not saved / check value";
        if (ok || mode == Mode::Confirm) {
            clear();
            mode = Mode::List;
        }
    }
    void changeLock()
    {
        const auto flags = mesh.protection();
        if (!index || !(flags & 4)) {
            mode = Mode::NewPin;
            return;
        }
        finish(mesh.protect((flags & 3) ^ (1u << (index - 1)), {}));
    }

    void select()
    {
        if (group == Group::Main) {
            if (menu[index].action == DeviceOp::SmartProfile)
                return openProfile(ProfilePage::Position);
            parent = index;
            group = menu[index].group;
            index = 0;
            if (group == Group::Security && (mesh.protection() & 4))
                mode = Mode::Verify;
            return;
        }
        if (group == Group::Slots) {
            slot = index;
            group = Group::Channel;
            index = 0;
            return;
        }
        if (group == Group::Security)
            return changeLock();
        const auto &item = items()[index];
        if (group == Group::Channel && index && !mesh.channelName(slot)) {
            feedback = "Set the channel name first";
            return;
        }
        if (item.action == DeviceOp::HistoryStatus || item.action == DeviceOp::PowerPolicyMenu) {
            devicePanel.reset(new (std::nothrow) DevicePanel(mesh, item.action == DeviceOp::HistoryStatus));
            if (!devicePanel)
                feedback = "Not enough memory";
            return;
        }
        if (item.action == DeviceOp::InviteChannel) {
            if (mesh.protection() & 4)
                mode = Mode::Verify;
            else
                openInvite();
            return;
        }
        if (item.action == DeviceOp::BrokerProfile)
            return openProfile(ProfilePage::Broker);
        if (item.action == DeviceOp::WifiEnterprise)
            return openProfile(ProfilePage::Wifi);
        if (item.action == DeviceOp::RoutingProfile)
            return openProfile(ProfilePage::Route);
        if (item.action == DeviceOp::RadioProfileMenu)
            return openProfile(ProfilePage::Radio);
        if (item.warning) {
            if ((mesh.protection() & 4) &&
                (item.action == DeviceOp::Backup || item.action == DeviceOp::Restore || item.action == DeviceOp::ResetConfig ||
                 item.action == DeviceOp::Repair || item.action == DeviceOp::ClearChats || item.action == DeviceOp::ClearNodes ||
                 item.action == DeviceOp::GenerateKey || item.action == DeviceOp::ShareChannel ||
                 item.action == DeviceOp::SaveUiProfile || item.action == DeviceOp::LoadUiProfile ||
                 item.action == DeviceOp::RefreshBackup)) {
                mode = Mode::Verify;
                return;
            }
            if (item.pref == Pref::ChannelDelete)
                input.set("Delete");
            mode = Mode::Confirm;
            return;
        }
        if (item.action == DeviceOp::Address) {
            address = mesh.networkAddress();
            option = 0;
            mode = Mode::Address;
            return;
        }
        if (item.action == DeviceOp::Connectivity) {
            mode = Mode::Status;
            return;
        }
        if (item.action == DeviceOp::TimeoutSeconds) {
            input.set(mesh.describe(item.action));
            mode = Mode::Edit;
            return;
        }
        if (item.action == DeviceOp::ShareContact) {
            if (mesh.shareContact(qr)) {
                mode = Mode::Qr;
                qrOpened = ticks();
            } else
                feedback = "Unavailable";
            return;
        }
        if (item.action == DeviceOp::Language) {
            mode = Mode::Pick;
            option = unsigned(mesh.uiLanguage());
            return;
        }
        if (item.pref == Pref::Count)
            return finish(mesh.perform(item.action));
        const unsigned n = mesh.choices(item.pref);
        if (!n && (item.pref == Pref::Region || item.pref == Pref::Preset)) {
            feedback = "Check region";
            return;
        }
        if (n) {
            option = 0;
            const auto value = mesh.setting(item.pref, slot);
            for (unsigned i = 0; i < n; ++i)
                if (value == mesh.choice(item.pref, i))
                    option = i;
            mode = Mode::Pick;
        } else {
            mode = Mode::Edit;
            input.set(secret(item.pref) ? "" : mesh.setting(item.pref, slot));
            input.text.reserve(65);
        }
    }

    void acceptPin()
    {
        if (mode == Mode::Verify) {
            if (mesh.unlock(input.text)) {
                if (group == Group::Channel && items()[index].action == DeviceOp::InviteChannel) {
                    mode = Mode::List;
                    openInvite();
                } else
                    mode = group == Group::Security ? Mode::List : Mode::Confirm;
            } else
                feedback = "Incorrect PIN";
            clear();
        } else if (!AccessGate::validPin(input.text)) {
            feedback = "Six digits, not all zero";
        } else if (mode == Mode::NewPin) {
            firstPin = input.text;
            wipe(input.text);
            input.cursor = 0;
            mode = Mode::RepeatPin;
        } else if (input.text != firstPin) {
            clear();
            mode = Mode::NewPin;
            feedback = "PINs do not match";
        } else {
            const unsigned flags = (mesh.protection() & 3) | (index ? 1u << (index - 1) : 0u);
            const bool ok = mesh.protect(flags, input.text);
            clear();
            mode = Mode::List;
            finish(ok);
        }
    }

    void edit(Key key)
    {
        const auto code = key.code;
        const auto pref = items()[index].pref;
        if (code == Enter) {
            if (pinMode())
                return acceptPin();
            if (items()[index].action == DeviceOp::TimeoutSeconds) {
                uint16_t seconds = 0;
                return finish(radio_settings::slot(input.text, 900, seconds) && mesh.perform(DeviceOp::TimeoutSeconds, seconds));
            }
            if (secret(pref) && !input.text.empty()) {
                mode = Mode::Confirm;
                return;
            }
            return finish(mesh.apply(pref, slot, input.text), group == Group::Network ? "Saved / restart to apply" : "Saved");
        }
        if (code == Backspace) {
            if (key.held) {
                wipe(input.text);
                input.cursor = 0;
            } else
                input.erase();
        } else if (code == Left)
            input.left();
        else if (code == Right)
            input.right();
        else if (code == Diacritic && !pinMode() && !secret(pref))
            input.rotate();
        else if (code >= 32 && code < 127 && (!pinMode() || (code >= '0' && code <= '9'))) {
            if (input.text.size() < (pinMode() ? 6u : 64u))
                input.insert(std::string(1, char(code)));
        }
    }
    std::string value(const Item &item, unsigned i) const
    {
        if (group == Group::Security) {
            const auto flags = mesh.protection();
            if (!i)
                return flags & 4 ? "Set" : "None";
            return flags & (1u << (i - 1)) ? "On" : "Off";
        }
        if (group == Group::Main)
            return ">";
        if (item.action == DeviceOp::PowerPolicyMenu || item.action == DeviceOp::HistoryStatus ||
            item.action == DeviceOp::WifiEnterprise || item.action == DeviceOp::InviteChannel ||
            item.action == DeviceOp::RoutingProfile || item.action == DeviceOp::RadioProfileMenu)
            return ">";
        if (item.pref != Pref::Count)
            return secret(item.pref) ? "Hidden" : mesh.setting(item.pref, slot);
        return mesh.describe(item.action);
    }

  public:
    explicit Setup(Mesh &m) : mesh(m) {}
    ~Setup()
    {
        if (mode == Mode::Transfer)
            mesh.stopMapTransfer();
        if (mode == Mode::Importing)
            mesh.cancelImport();
        clear();
    }
    bool trustPeer(uint32_t id)
    {
        receiving = true;
        invitePanel.reset(new (std::nothrow) InvitePanel(mesh, id));
        return invitePanel != nullptr;
    }
    bool incoming()
    {
        receiving = true;
        openInvite();
        return invitePanel != nullptr;
    }
    void radioSetup(bool region)
    {
        group = Group::Radio;
        parent = 1;
        index = region ? 0 : 3;
    }
    void channel(unsigned id)
    {
        group = Group::Channel;
        slot = id;
        parent = 2;
    }
    bool expireQr(uint32_t now)
    {
        if (mode != Mode::Qr || now - qrOpened < 30000)
            return false;
        qr.clear();
        mode = Mode::List;
        return true;
    }
    bool scanDue(uint32_t now) const { return profile && profile->scanDue(now); }
    bool animateProfile(uint32_t now) const
    {
        return devicePanel   ? devicePanel->animate(now)
               : invitePanel ? invitePanel->animate(now)
                             : profile && profile->animate(now);
    }
    void paintOverlay(Raster &r) const
    {
        if (devicePanel)
            return devicePanel->paint(r);
        if (invitePanel)
            return invitePanel->paint(r);
        if (profile)
            return profile->paint(r);
        if (mode == Mode::Status)
            return paintWifi(r);
        if (mode != Mode::Qr || !qr.size())
            return;
        const int pitch = 178 / int(qr.size()), side = pitch * int(qr.size());
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                r.put((320 - side) / 2 + x, 37 + (180 - side) / 2 + y, r.inverted == qr.dark(x / pitch, y / pitch));
    }
    bool key(Key k)
    {
        feedback = nullptr;
        if (devicePanel) {
            if (!devicePanel->key(k))
                devicePanel.reset();
            return true;
        }
        if (invitePanel) {
            if (!invitePanel->key(k)) {
                invitePanel.reset();
                return !receiving;
            }
            return true;
        }
        if (profile) {
            if (!profile->key(k))
                profile.reset();
            return true;
        }
        if (mode == Mode::Address || mode == Mode::AddressEdit || mode == Mode::AddressConfirm) {
            addressKey(k);
            return true;
        }
        if (mode == Mode::Status && k.code == Right) {
            const auto link = mesh.connection();
            address = mesh.networkAddress();
            if (!address.manual && link.wifi)
                address.values = link.ip.values;
            mode = Mode::Address;
            option = 0;
            return true;
        }
        if (mode == Mode::Qr || mode == Mode::Status) {
            if (k.code == Escape || k.code == Left || k.code == Enter) {
                qr.clear();
                mode = Mode::List;
            }
            return true;
        }
        if (mode == Mode::Importing) {
            if (k.code == Escape || k.code == Left || (k.code == Enter && mesh.importState() != ImportState::Reading)) {
                mesh.cancelImport();
                mode = Mode::List;
            }
            return true;
        }
        if (mode == Mode::Transfer) {
            if (k.code == Escape || k.code == Left || k.code == Enter) {
                mesh.stopMapTransfer();
                mode = Mode::List;
            }
            return true;
        }
        if (k.code == Escape || (k.code == Left && (mode == Mode::List || mode == Mode::Pick))) {
            const bool verify = mode == Mode::Verify && group == Group::Security;
            if (mode != Mode::List) {
                clear();
                mode = Mode::List;
                if (!verify)
                    return true;
            }
            if (group == Group::Main)
                return false;
            if (group == Group::Channel) {
                group = Group::Slots;
                index = slot;
            } else {
                group = Group::Main;
                index = parent;
            }
            return true;
        }
        if (mode == Mode::Confirm) {
            if (k.code == Enter && k.held) {
                const auto &item = items()[index];
                if (item.action == DeviceOp::GenerateKey) {
                    finish(mesh.generateChannelKey(slot), "New key saved");
                    return true;
                }
                if (item.action == DeviceOp::ShareChannel) {
                    if (mesh.shareChannel(slot, qr)) {
                        mode = Mode::Qr;
                        qrOpened = ticks();
                    } else
                        finish(false);
                    return true;
                }
                if (item.action == DeviceOp::FileServer) {
                    if (mesh.startMapTransfer())
                        mode = Mode::Transfer;
                    else {
                        mode = Mode::List;
                        feedback = "Check Wi-Fi and SD";
                    }
                    return true;
                }
                const bool ok = item.pref == Pref::Count ? mesh.perform(item.action) : mesh.apply(item.pref, slot, input.text);
                if (ok && item.action == DeviceOp::Import) {
                    mode = Mode::Importing;
                    return true;
                }
                finish(ok, item.pref == Pref::Password ? "Saved / restart to apply" : "Done");
                if (!ok && item.action == DeviceOp::Backup)
                    feedback = "Check SD / existing file";
            }
        } else if (mode == Mode::List || mode == Mode::Pick) {
            auto &pos = mode == Mode::List ? index : option;
            const unsigned n = count();
            if (!n)
                return true;
            if (k.code == Up || k.code == Down)
                pos = (pos + (k.code == Up ? n - 1 : 1)) % n;
            if (k.code == Enter || k.code == Right) {
                if (mode == Mode::List)
                    select();
                else if (pickingLanguage())
                    finish(mesh.perform(DeviceOp::Language, option));
                else {
                    const auto pref = items()[index].pref;
                    const auto value = mesh.choice(pref, option);
                    if (pref == Pref::Region || (pref == Pref::Tx && value == "On")) {
                        input.set(value);
                        mode = Mode::Confirm;
                    } else
                        finish(mesh.apply(pref, slot, value), group == Group::Network ? "Saved / restart to apply" : "Saved");
                }
            }
        } else
            edit(k);
        return true;
    }

    void draw(slint::ListFrame &p) const
    {
        if (devicePanel)
            return devicePanel->draw(p);
        if (invitePanel)
            return invitePanel->draw(p);
        if (profile)
            return profile->draw(p);
        const auto tr = [&](const char *s) { return trStatic(p.language, s); };
        if (mode == Mode::List || mode == Mode::Pick) {
            const unsigned n = count(), pos = mode == Mode::Pick ? option : index;
            std::string title = group == Group::Main      ? tr("Device setup")
                                : group == Group::Channel ? std::string(tr("Channel")) + " " + std::to_string(slot)
                                                          : tr(menu[parent].label);
            if (mode == Mode::Pick)
                title = tr(items()[index].label);
            p.title(title, feedback ? tr(feedback) : std::to_string(pos + 1) + " / " + std::to_string(n));
            const unsigned top = pos < 6 ? 0 : pos - 5;
            for (unsigned i = top; i < n && i < top + 6; ++i) {
                const int y = 37 + (i - top) * 30;
                if (pickingLanguage()) {
                    p.row(y, 30, i == pos, i == unsigned(mesh.uiLanguage()) ? Icon{icons::Check} : Icon{}, languages[i].name,
                          languages[i].code);
                } else if (mode == Mode::Pick) {
                    const auto label = mesh.choice(items()[index].pref, i);
                    const auto pref = items()[index].pref;
                    const bool fixed = pref == Pref::Wifi || pref == Pref::Mqtt || pref == Pref::Tx || pref == Pref::ChannelMute;
                    p.row(y, 30, i == pos, i == pos ? Icon{icons::Check} : Icon{}, fixed ? tr(label.c_str()) : label.c_str());
                } else if (group == Group::Slots)
                    p.row(y, 30, i == pos, icons::Channel, "CH " + std::to_string(i),
                          mesh.channelName(i) ? mesh.channelName(i) : tr("Empty"));
                else {
                    const auto &item = items()[i];
                    const auto data = value(item, i);
                    const auto key = item.pref;
                    const bool fixed = group == Group::Security || key == Pref::Tx || key == Pref::Wifi || key == Pref::Mqtt ||
                                       key == Pref::ChannelMute || secret(key) ||
                                       (group == Group::Display && item.action != DeviceOp::Language);
                    p.row(y, 30, i == pos, item.icon, tr(item.label), fixed ? tr(data.c_str()) : data.c_str());
                }
            }
            p.footer("Back", "Up", "Down", mode == Mode::Pick ? "Apply" : "Open");
            return;
        }
        p.frame.mode = slint::Work;
        const auto &item = items()[index];
        if (mode == Mode::Address || mode == Mode::AddressEdit || mode == Mode::AddressConfirm)
            return addressPanel(p);
        if (mode == Mode::Status)
            return networkPanel(p);
        if (mode == Mode::Qr) {
            p.title(tr(item.label), mode == Mode::Qr ? "30 s" : "M9");
            p.footer("Back", "", "", "Close");
            return;
        }
        if (mode == Mode::Importing) {
            const auto state = mesh.importState();
            p.title(tr("Import MUI chats"), "LittleFS");
            p.text(10, 78, 300,
                   tr(state == ImportState::Reading ? "Reading history..."
                      : state == ImportState::Done  ? "Import complete"
                                                    : "Cannot import"),
                   20, INK, Align::Center);
            p.text(10, 132, 300, tr(state == ImportState::Failed ? "Check logs and free chat space" : "Original logs are kept"),
                   14, INK, Align::Center);
            p.footer(state == ImportState::Reading ? "Cancel" : "Back", "", "", state == ImportState::Reading ? "" : "Close");
            return;
        }
        if (mode == Mode::Transfer) {
            const auto state = mesh.mapTransferStatus();
            p.title(tr("Receive map"), "FTP / Wi-Fi");
            if (state.active && state.phase != MapTransferPhase::Complete) {
                p.text(10, 48, 300, std::string(state.address) + ":2121", 20, INK, Align::Center);
                p.box(10, 82, 300, 45, INK, 5);
                p.text(14, 93, 292, std::string("map   /   ") + state.pin, 20, AMBER, Align::Center);
                p.text(10, 140, 300, "STOR gmapsupp.img", 14, INK, Align::Center);
                const auto progress = state.error == MapTransferError::InvalidMap ? tr("Invalid map")
                                      : state.error == MapTransferError::Storage  ? tr("Check SD card")
                                                                                  : std::to_string(state.bytes / 1024) + " KiB";
                p.text(10, 170, 300, progress, 14, INK, Align::Center);
            } else {
                const auto msg = state.phase == MapTransferPhase::Complete         ? "Map saved"
                                 : state.error == MapTransferError::Timeout        ? "Transfer timed out"
                                 : state.error == MapTransferError::InvalidMap     ? "Invalid map"
                                 : state.error == MapTransferError::Storage        ? "Check SD card"
                                 : state.error == MapTransferError::Authentication ? "Login failed"
                                                                                   : "Server stopped";
                p.text(10, 92, 300, tr(msg), 20, INK, Align::Center);
            }
            p.footer("Back", "", "", state.active ? "Stop" : "Close");
            return;
        }
        if (mode == Mode::Confirm) {
            p.title(tr(item.label), item.pref == Pref::Region ? input.text : tr("Confirm"));
            p.box(7, 48, 306, 106, INK, 6);
            const auto *warning = item.warning            ? item.warning
                                  : item.pref == Pref::Tx ? "Enable radio transmission in the selected region?"
                                  : item.pref == Pref::Region
                                      ? "Region may change preset and slot. First setup keeps TX off. Restart before enabling TX."
                                  : input.text == "Open" ? "Remove encryption? Others may read this traffic."
                                                         : "Replace the saved value?";
            p.text(18, 60, 284, tr(warning), 14, AMBER, Align::Start, 84);
            p.text(7, 168, 306, tr("Hold Enter to confirm"), 20, INK, Align::Center);
            p.footer("Cancel", "", "", "Hold OK");
            return;
        }
        const bool mask = pinMode() || secret(item.pref);
        p.title(tr(mode == Mode::Verify      ? "Current PIN"
                   : mode == Mode::NewPin    ? "New PIN"
                   : mode == Mode::RepeatPin ? "Repeat PIN"
                                             : item.label),
                tr(mask ? "Private" : "Edit"));
        const auto &text = input.text;
        std::string line = mask ? std::string(text.size(), '*') : text;
        line.insert(input.cursor, "|");
        p.box(7, 52, 306, 80, INK, 6);
        p.text(16, 62, 288, line, 14, AMBER, Align::Start, 65);
        const char *hint = pinMode()                       ? "Enter six digits"
                           : item.pref == Pref::Slot       ? "0 = automatic"
                           : item.pref == Pref::ChannelKey ? "32/64 hex, Default, Open or Inherit"
                           : item.pref == Pref::Password   ? "Blank keeps password. Open clears it."
                                                           : "Hold Delete to clear";
        p.text(12, 144, 296,
               tr(feedback                                  ? feedback
                  : item.action == DeviceOp::TimeoutSeconds ? "0 - 900 s"
                                                            : hint),
               14, INK, Align::Start, 48);
        p.footer("Cancel", "Left", "Right", "Save");
    }
};
} // namespace flipctl
