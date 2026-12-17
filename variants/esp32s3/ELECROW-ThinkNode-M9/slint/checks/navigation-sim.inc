std::vector<NodeRecord> navigationIgnored;
std::vector<Waypoint> navigationWaypoints;
uint32_t navigationRequestedPeer = 0;
RequestKind navigationRequestedKind = RequestKind::Position;
uint32_t requestNode(uint32_t node, RequestKind kind) override
{
    if (settingsLocked || !saveOk || !peers.count(node))
        return 0;
    navigationRequestedPeer = node;
    navigationRequestedKind = kind;
    return ++requests;
}
unsigned ignoredCount() const override
{
    return navigationIgnored.size();
}
NodeRecord ignoredAt(unsigned i) const override
{
    return i < navigationIgnored.size() ? navigationIgnored[i] : NodeRecord{};
}
unsigned waypointCount() const override
{
    return navigationWaypoints.size();
}
Waypoint waypointAt(unsigned i) const override
{
    return i < navigationWaypoints.size() ? navigationWaypoints[i] : Waypoint{};
}
Place fixedPosition() const override
{
    return fixedPlace;
}
