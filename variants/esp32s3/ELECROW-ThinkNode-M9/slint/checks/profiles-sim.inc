    MqttProfile testBroker{};
    RadioProfile testRadio{};
    PositionProfile testPosition{};
    std::array<ChannelRoute,8> testRoutes{};
    unsigned profileWrites=0;
    bool passwordSubmitted=false;
    WifiProfile testEnterprise = [] { WifiProfile p; p.ssid="M9 demo"; return p; }();
    unsigned enterpriseWrites=0;
    bool enterprisePasswordSubmitted=false;
    bool testWifiEnabled=false, scanning=false, scanStartOk=true;
    unsigned scanStarts=0, scanStops=0;
    WifiScanResult testScan{};
    WifiProfile::Ca submittedEnterpriseCa=WifiProfile::Ca::Builtin;
    MqttProfile brokerDefaults() const override {
        MqttProfile result;
        result.host=std::string(mqtt_profile::defaultHost);
        result.user="meshdev";
        result.root="msh";
        result.hasPassword=true;
        result.useDefaultAccount=true;
        return result;
    }
    void seedProfiles(){
        profileWrites=0;
        passwordSubmitted=false;
        testEnterprise={};
        testEnterprise.ssid="test-network";
        enterpriseWrites=0;
        enterprisePasswordSubmitted=false;
        testWifiEnabled=false;
        scanning=false;
        scanStarts=scanStops=0;
        testScan={};
        submittedEnterpriseCa=WifiProfile::Ca::Builtin;
        testBroker=brokerDefaults();
        testRoutes={};
        testRoutes[0].precision=13;
        testRoutes[3].precision=16;
        testRadio={};
        testRadio.hopLimit=3;
        testRadio.txPower=17;
        testRadio.minPower=-17;
        testRadio.maxPower=22;
        testRadio.usePreset=true;
        testRadio.bandwidth=250;
        testRadio.spreadFactor=11;
        testRadio.codingRate=5;
        testRadio.ignoreMqtt=true;
        testRadio.boostedSupported=true;
        testPosition={};
        testPosition.smartEnabled=true;
        testPosition.smartDistance=100;
        testPosition.smartInterval=30;
        testPosition.broadcastInterval=900;
        testPosition.gpsInterval=120;
        testPosition.gpsMode=1;
        testPosition.gpsAvailable=true;
        testPosition.flags=1|2|32|128|256|512;
    }
    MqttProfile mqttProfile()const override{return testBroker;}
    WifiProfile wifiProfile()const override{return testEnterprise;}
    bool saveWifi(const WifiProfile &value,const std::string &password) override {
        if(!allowProfile() || wifi_profile::validate(value,testEnterprise,password)!=wifi_profile::Error::None)
            return false;
        enterprisePasswordSubmitted=!password.empty();
        submittedEnterpriseCa=value.ca;
        const bool hadPassword=testEnterprise.hasPassword;
        testEnterprise=value;
        if(value.method==WifiProfile::Method::Open)testEnterprise.hasPassword=false;
        else {
            testEnterprise.hasPassword=hadPassword||enterprisePasswordSubmitted;
            if(value.ca==WifiProfile::Ca::Import)testEnterprise.ca=WifiProfile::Ca::Stored;
        }
        ++enterpriseWrites;
        return true;
    }
    bool startWifiScan() override {
        if(!scanStartOk || scanning)return false;
        scanning=true;
        ++scanStarts;
        testScan={WifiScanResult::State::Running,{}};
        return true;
    }
    WifiScanResult wifiScanResult() const override{return testScan;}
    void stopWifiScan() override {if(scanning){scanning=false;++scanStops;}}
    RadioProfile radioProfile()const override{return testRadio;}
    PositionProfile positionProfile()const override{return testPosition;}
    ChannelRoute channelRoute(unsigned slot)const override{return testRoutes.at(slot);}
    unsigned channelPrecisionLimit(unsigned slot)const override{return channelName(slot)?(slot?32:15):0;}
    bool allowProfile() const {return saveOk&&!locked&&!pair&&!settingsLocked&&!screenLocked();}
    bool saveMqtt(const MqttProfile &value,const std::string &key,bool clear) override {
        if(!allowProfile())return false;
        testBroker=value;
        passwordSubmitted=!key.empty();
        testBroker.hasPassword=!clear&&(passwordSubmitted||testBroker.hasPassword);
        ++profileWrites;
        return true;
    }
    bool saveRoute(unsigned slot,const ChannelRoute &value)override {
        if(!allowProfile()||!channelName(slot)||value.precision>channelPrecisionLimit(slot))return false;
        testRoutes[slot]=value;
        ++profileWrites;
        return true;
    }
    bool saveRadio(const RadioProfile &value) override {
        if(!allowProfile())return false;
        testRadio=value;
        ++profileWrites;
        return true;
    }
    bool savePosition(const PositionProfile &value) override {
        if(!allowProfile())return false;
        testPosition=value;
        ++profileWrites;
        return true;
    }
