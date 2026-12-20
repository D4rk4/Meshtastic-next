#include "profiles-sim.inc"
    AccessGate gate;
    unsigned protectionBits = 0;
    uint32_t testCode = 0;
    unsigned writes = 0, operations = 0;
    DeviceOp lastOperation = DeviceOp::Reboot;
    std::array<std::string, unsigned(Pref::Count)> prefs{"M9", "Podgorica M9", "EU_868", "LONG_FAST", "0",
                                                      "", "", "Off", "", "Off", "M9 demo", "", "Off", "On"};
    std::array<std::string, 8> names{"LongFast", "", "", "Team"};
    bool screenLocked() const override { return gate.screenLocked(protectionBits & 1); }
    bool unlockScreen(const std::string &value) override { return gate.verify(value, testCode, now, true); }
    bool pinPaused() const override { return gate.paused(now); }
    unsigned protection() const override { return protectionBits; }
    bool protect(unsigned flags, const std::string &pin) override
    {
        if (settingsLocked || screenLocked() || !saveOk)
            return false;
        if (!pin.empty()) {
            if (!AccessGate::validPin(pin))
                return false;
            testCode = std::strtoul(pin.c_str(), nullptr, 10);
        }
        protectionBits = flags | (testCode ? 4 : 0);
        gate.authorized(now);
        return true;
    }

    std::string setting(Pref pref, unsigned channel) const override
    {
        if(pref==Pref::Mqtt)return testBroker.enabled?"On":"Off";
        if(pref==Pref::Wifi)return testWifiEnabled?"On":"Off";
        if(pref==Pref::SSID)return testEnterprise.ssid;
        return pref == Pref::ChannelName ? names.at(channel) : prefs.at(unsigned(pref));
    }
    unsigned choices(Pref pref) const override
    {
        if (pref == Pref::Region || pref == Pref::Preset)
            return 5;
        return pref == Pref::Tx || pref == Pref::Wifi || pref == Pref::Mqtt || pref == Pref::ChannelMute ? 2 : 0;
    }
    std::string choice(Pref pref, unsigned i) const override
    {
        constexpr const char *regions[] = {"UNSET", "US", "EU_433", "EU_868", "UK_868"};
        constexpr const char *presets[] = {"LONG_FAST", "LONG_SLOW", "MEDIUM_FAST", "SHORT_FAST", "SHORT_SLOW"};
        if (i >= choices(pref))
            return {};
        return pref == Pref::Region ? regions[i] : pref == Pref::Preset ? presets[i] : i ? "On" : "Off";
    }

    bool apply(Pref pref, unsigned channel, const std::string &value) override
    {
        if (settingsLocked || screenLocked() || !saveOk || channel >= names.size() || pref == Pref::Count)
            return false;
        if (wifi_profile::enterprise(testEnterprise.method) && (pref == Pref::SSID || pref == Pref::Password))
            return false;
        if (pref == Pref::ChannelDelete) {
            if (value != "Delete" || !channel || names[channel].empty())
                return false;
            names[channel].clear();
        } else if (pref == Pref::ChannelName) {
            if (!radio_settings::text(value, 11))
                return false;
            names[channel] = value;
        } else if (pref == Pref::ChannelKey) {
            radio_settings::Key k;
            if (!radio_settings::channelKey(value, !channel, k))
                return false;
        } else if (pref == Pref::Password) {
            if (!radio_settings::wifiPassword(value))
                return false;
        } else {
            if (pref == Pref::Wifi)
                testWifiEnabled = value == "On";
            if (pref == Pref::SSID)
                testEnterprise.ssid = value;
            if (pref == Pref::Slot) {
                uint16_t slot;
                if (!radio_settings::slot(value, 104, slot))
                    return false;
            }
            if (pref == Pref::ShortName && !radio_settings::text(value, 4))
                return false;
            prefs[unsigned(pref)] = value;
        }
        ++writes;
        return true;
    }
    Criteria prefsFilter;
    Place saved, fixedPlace;
    bool us=false, banners=true;
    unsigned generated=0, shared=0;
    Criteria criteria() const override {return prefsFilter;}
    bool saveCriteria(const Criteria &c) override {
        if(!saveOk||settingsLocked)return false;
        prefsFilter=c;
        return true;
    }
    bool saveHome(Place place) override {
        if(!saveOk||settingsLocked)return false;
        saved=place;
        return true;
    }
    bool setFixed(Place place) override {
        if(!saveOk||settingsLocked)return false;
        fixedPlace=place;
        return true;
    }
    Place homePosition()const override{return saved;}
    bool fixed()const override{return fixedPlace.valid();}
    bool imperial()const override{return us;}
    flipctl::IPv4 storedIp{};
    Connection network{true,true,true,false,true,true,-61,6,"Skadar Lake",{false,{0x2a0200c0,0x00ffffff,0x010200c0,0x09090909}}};
    Connection connection()const override{return network;}
    flipctl::IPv4 networkAddress()const override{return storedIp;}
    bool storeAddress(const flipctl::IPv4 &value)override{
        if(!saveOk||settingsLocked||!value.valid())return false;
        storedIp=value;return true;
    }
    bool shareContact(ShareQr &out)override {
        if(settingsLocked || !saveOk)return false;
        QRCode qr{};
        uint8_t bytes[128]{};
        char text[]="M9 / simulated public contact";
        ++shared;
        return lgfx_qrcode_initBytes(&qr,bytes,3,ECC_LOW,reinterpret_cast<uint8_t *>(text),strlen(text))==0 &&
               out.set(qr.size,bytes,lgfx_qrcode_getBufferSize(3));
    }
    bool shareChannel(unsigned slot,ShareQr &out)override {return channelName(slot)&&shareContact(out);}
    bool generateChannelKey(unsigned slot)override {
        if(settingsLocked||!saveOk||!channelName(slot))return false;
        ++generated;return true;
    }
    NodeSensors sensors(uint32_t id) const override
    {
        return (id==11||id==10) ? NodeSensors{true,true,true,true,true,48,3.98f,13.4f,68.0f,1012.4f,true,true,true,42,3.31f,81.0f} : NodeSensors{};
    }
    ImportState importState() const override { return ImportState::Done; }
    MapTransferStatus transfer{};
    bool startMapTransfer() override
    {
        if (!saveOk || settingsLocked || screenLocked())
            return false;
        transfer = {true, MapTransferPhase::Listening, MapTransferError::None, 0, "192.0.2.1", "00000000"};
        return true;
    }
    void stopMapTransfer() override { transfer = {}; }
    MapTransferStatus mapTransferStatus() const override { return transfer; }
    bool light = false;
    Language language = Language::English;
    unsigned backlight = 2, ringtone = 0;
    bool inverted() const override { return light; }
    Language uiLanguage() const override { return language; }
    std::string describe(DeviceOp op) const override
    {
        switch (op) {
        case DeviceOp::TimeoutSeconds:return std::to_string(settings.screen_timeout);
        case DeviceOp::BannerAlert:return banners?"On":"Off";
        case DeviceOp::Units:return us?"Imperial":"Metric";
        case DeviceOp::Theme: return light ? "Inverted" : "Classic";
        case DeviceOp::Language: return localeInfo(uiLanguage()).name;
        case DeviceOp::Ringtone: return ringtone == 0 ? "Bell" : ringtone == 1 ? "Pulse" : "Chirp";
        case DeviceOp::Backlight: return backlight == 2 ? "Auto" : backlight ? "On" : "Off";
        default: return {};
        }
    }
    bool perform(DeviceOp op, uint32_t id = 0) override
    {
        if (screenLocked() || settingsLocked || !saveOk)
            return false;
        if (op == DeviceOp::Favorite) {
            if (!peers.count(id))
                return false;
            peers.at(id).favorite = !peers.at(id).favorite;
            ++revision;
        }
        if(op==DeviceOp::BannerAlert)banners=!banners;
        if(op==DeviceOp::Units)us=!us;
        if(op==DeviceOp::TimeoutSeconds){if(id>900)return false;settings.screen_timeout=id;}
        if (op == DeviceOp::Theme)
            light = !light;
        if (op == DeviceOp::Language) {
            if (id >= languages.size())
                return false;
            language = Language(id);
        }
        if (op == DeviceOp::Ringtone)
            ringtone = (ringtone + 1) % 3;
        if (op == DeviceOp::Backlight)
            backlight = (backlight + 1) % 3;
        if (op == DeviceOp::DeleteChat) {
            if (id != 11)
                return false;
            chat.messages.clear();
        }
        lastOperation = op;
        ++operations;
        return true;
    }
