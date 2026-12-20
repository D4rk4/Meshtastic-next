mutable wifi::NetworkScan wifiScan;

bool startWifiScan() override
{
    return writable() && wifiScan.start();
}

void stopWifiScan() override
{
    wifiScan.stop();
}

WifiScanResult wifiScanResult() const override
{
    WifiScanResult result;
    switch (wifiScan.poll()) {
    case wifi::ScanStatus::Running:
        result.state = WifiScanResult::State::Running;
        return result;
    case wifi::ScanStatus::Failed:
        return result;
    case wifi::ScanStatus::Ready:
        result.state = WifiScanResult::State::Ready;
        break;
    }
    result.networks.reserve(wifiScan.count());
    for (size_t i = 0; i < wifiScan.count(); ++i) {
        const auto &ap = wifiScan.results()[i];
        if (!radio_settings::text(ap.ssid, sizeof(config.network.wifi_ssid) - 1))
            continue;
        using Method = WifiProfile::Method;
        const Method method = ap.security == wifi::NetworkSecurity::Enterprise ? Method::Peap
                            : ap.security == wifi::NetworkSecurity::Personal   ? Method::Personal
                                                                              : Method::Open;
        result.networks.push_back({ap.ssid, method, ap.rssi});
    }
    return result;
}

WifiProfile wifiProfile() const override
{
    WifiProfile result;
    if (redacted())
        return result;
    result.ssid = config.network.wifi_ssid;
    if (!config.has_wifi_enterprise) {
        result.hasPassword = config.network.wifi_psk[0] != 0;
        result.method = result.hasPassword || result.ssid.empty() ? WifiProfile::Method::Personal : WifiProfile::Method::Open;
        return result;
    }
    const auto &p = config.wifi_enterprise;
    result.method = static_cast<WifiProfile::Method>(p.method);
    result.username = p.username;
    result.identity = p.identity;
    result.domain = p.domain;
    result.hasPassword = p.password[0] != 0;
    result.ca = p.use_custom_ca ? WifiProfile::Ca::Stored : WifiProfile::Ca::Builtin;
    result.ignoreServerCertificate = p.ignore_server_certificate;
    return result;
}

bool saveWifi(const WifiProfile &draft, const std::string &password) override
{
    using Method = WifiProfile::Method;
    if (!writable() || !lit || wifi_profile::validate(draft, wifiProfile(), password) != wifi_profile::Error::None)
        return false;

    struct Stage {
        meshtastic_LocalConfig value;
        wifiEnterprise::Profile profile{};
        ~Stage() { meshtastic_security::secure_zero(this, sizeof(*this)); }
    } stage{config};
    auto &next = stage.value;
    auto &net = next.network;
    next.has_network = true;
    static_assert(wifi_profile::ssidBytes + 1 == sizeof(net.wifi_ssid));
    std::memset(net.wifi_ssid, 0, sizeof(net.wifi_ssid));
    std::memcpy(net.wifi_ssid, draft.ssid.data(), draft.ssid.size());

    if (draft.method == Method::Personal || draft.method == Method::Open) {
        next.has_wifi_enterprise = false;
        meshtastic_security::secure_zero(&next.wifi_enterprise, sizeof(next.wifi_enterprise));
        if (draft.method == Method::Open || !password.empty()) {
            meshtastic_security::secure_zero(net.wifi_psk, sizeof(net.wifi_psk));
            if (draft.method == Method::Personal)
                std::memcpy(net.wifi_psk, password.data(), password.size());
        }
    } else {
        static_assert(unsigned(Method::TtlsMschap) == meshtastic_Config_WifiEnterpriseConfig_Method_TTLS_MSCHAP);
        auto &p = stage.profile;
        static_assert(wifi_profile::usernameBytes + 1 == sizeof(p.username) && wifi_profile::identityBytes + 1 == sizeof(p.identity));
        static_assert(wifi_profile::domainBytes + 1 == sizeof(p.domain) && wifi_profile::passwordBytes + 1 == sizeof(p.password));
        p.method = static_cast<decltype(p.method)>(draft.method);
        p.use_custom_ca = draft.ca != WifiProfile::Ca::Builtin;
        p.ignore_server_certificate = draft.ignoreServerCertificate;
        std::memcpy(p.username, draft.username.data(), draft.username.size());
        std::memcpy(p.identity, draft.identity.data(), draft.identity.size());
        std::memcpy(p.domain, draft.domain.data(), draft.domain.size());
        std::memcpy(p.password, password.data(), password.size());
        if (!wifiEnterprise::prepare(next, p))
            return false;
        if (!draft.ignoreServerCertificate && draft.ca == WifiProfile::Ca::Import && !wifiEnterprise::importCa(SD))
            return false;
        if (!draft.ignoreServerCertificate && draft.ca == WifiProfile::Ca::Stored && !wifiEnterprise::loadCa())
            return false;
        wifiEnterprise::apply(next, p);
    }
    if (!nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, &next))
        return false;
    restartAfterNetworkSave();
    return true;
}
