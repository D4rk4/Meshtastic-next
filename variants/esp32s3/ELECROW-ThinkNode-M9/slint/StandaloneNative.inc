mutable JournalMonitor journal;
JournalHealth journalHealth() const override
{
    return journal.observe(messageStore.m9HistoryReady(), messageStore.m9HistoryDurable(), ticks());
}
bool canRetryJournal() const override
{
    return messageStore.canRetryM9History();
}
bool retryJournal() override
{
    return writable() && messageStore.retryM9History();
}
bool cardReady() const override
{
    return SD.cardType() != CARD_NONE;
}

RadioHealth radioHealth() const override
{
    RadioHealth info;
    if (RadioLibInterface::instance)
        info.mhz = RadioLibInterface::instance->getFreq();
    if (airTime) {
        info.utilization = airTime->channelUtilizationPercent();
        info.air = airTime->utilizationTXPercent();
    }
    if (powerStatus && powerStatus->isInitialized()) {
        info.external = powerStatus->getHasUSB();
        if (powerStatus->getHasBattery() && powerStatus->getBatteryVoltageMv() > 0)
            info.millivolts = powerStatus->getBatteryVoltageMv();
    }
    return info;
}

PowerPolicy powerPolicy() const override
{
    return {parseOffset(config.device.tzdef), config.power.is_power_saving, config.power.on_battery_shutdown_after_secs,
            config.power.ls_secs};
}

bool savePowerPolicy(const PowerPolicy &next) override
{
    const auto old = powerPolicy();
    if (!writable() || (next.zone != old.zone && !validOffset(next.zone)) ||
        (next.shutdown != old.shutdown && !powerChoice(next.shutdown)) ||
        (next.lightSleep != old.lightSleep && !powerChoice(next.lightSleep)))
        return false;
    auto staged = std::unique_ptr<meshtastic_LocalConfig>(new (std::nothrow) meshtastic_LocalConfig(config));
    if (!staged)
        return false;
    staged->has_power = true;
    staged->power.is_power_saving = next.saving;
    staged->power.ls_secs = next.lightSleep;
    staged->power.on_battery_shutdown_after_secs = next.shutdown;
    if (old.zone != next.zone) {
        staged->has_device = true;
        strlcpy(staged->device.tzdef, offsetRule(next.zone).c_str(), sizeof(staged->device.tzdef));
    }
    if (!nodeDB->saveProto(configFileName, meshtastic_LocalConfig_size, &meshtastic_LocalConfig_msg, staged.get()))
        return false;
    config.has_power = true;
    config.power = staged->power;
    if (old.zone != next.zone) {
        config.has_device = true;
        strlcpy(config.device.tzdef, staged->device.tzdef, sizeof(config.device.tzdef));
        setenv("TZ", config.device.tzdef, 1);
        tzset();
    }
    return true;
}
