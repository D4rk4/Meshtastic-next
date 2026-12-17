unsigned pointWrites = 0, pointTransmissions = 0;
uint64_t pointRoute = 1;
WaypointAction lastPointAction = WaypointAction::Save;
uint32_t lastRecipient = 0;
uint64_t waypointDestinationRevision(WaypointAction action, uint32_t target) const override
{
    if (action == WaypointAction::Direct) {
        const auto it = peers.find(target);
        return it != peers.end() && it->second.hasKey && !it->second.hasBadKey ? pointRoute : 0;
    }
    return channelName(target) ? pointRoute : 0;
}
const char *waypointAction(WaypointAction action, const Waypoint &wp, uint32_t target, uint32_t duration,
                           uint64_t version) override
{
    if (!saveOk || locked || settingsLocked)
        return "Save failed";
    lastPointAction = action;
    if (action == WaypointAction::Save) {
        auto saved = wp;
        saved.id = lastWaypointId = ++pointWrites + 100;
        saved.owner = 10;
        saved.expire = duration ? clock + duration : 0;
        navigationWaypoints.push_back(saved);
    } else if (action == WaypointAction::Delete) {
        const auto it = std::find(navigationWaypoints.begin(), navigationWaypoints.end(), wp);
        if (it == navigationWaypoints.end())
            return "Waypoint changed";
        navigationWaypoints.erase(it);
    } else {
        if (!tx || !version || version != waypointDestinationRevision(action, target))
            return "Recipient changed";
        ++pointTransmissions;
        lastRecipient = target;
    }
    return nullptr;
}
