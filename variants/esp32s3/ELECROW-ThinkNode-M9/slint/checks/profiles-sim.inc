    MqttProfile testBroker{};
    RadioProfile testRadio{};
    PositionProfile testPosition{};
    std::array<ChannelRoute,8> testRoutes{};
    unsigned profileWrites=0;
    bool passwordSubmitted=false;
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
