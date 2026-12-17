invite_test::Peer *endpoint = nullptr;
uint32_t checkedPeer = 0;
invite::View invitation;
invite::View inviteStatus() const override
{
    if (!endpoint)
        return invitation;
    endpoint->clock = now;
    endpoint->session.tick();
    return endpoint->session.view();
}
bool inviteFingerprints(uint32_t peer, std::string &local, std::string &remote) const override
{
    local = "87C11F9A2EE4183DF12A6209AD4F3130";
    remote = "F4BA380D82CC1A871049821D226AD819";
    return peers.count(peer) && peers.at(peer).hasKey;
}
bool inviteVerified(uint32_t peer) const override
{
    return checkedPeer == peer;
}
bool inviteVerify(uint32_t peer, const std::string &shown, const std::string &fingerprint) override
{
    std::string local, remote;
    if (!inviteFingerprints(peer, local, remote) || local != shown || remote != fingerprint)
        return false;
    checkedPeer = peer;
    return true;
}
bool inviteForget(uint32_t peer) override
{
    if (checkedPeer != peer)
        return false;
    checkedPeer = 0;
    return true;
}
uint64_t version = 1;
uint64_t inviteRevision(unsigned) const override
{
    return version;
}
bool inviteStart(unsigned channel, uint32_t peer, uint64_t revision) override
{
    return revision == version && endpoint && channel == 3 && inviteVerified(peer) &&
           endpoint->session.start(channel, peer, endpoint->revision(endpoint->source));
}
bool inviteRespond(bool accept, uint64_t generation) override
{
    if (!endpoint) {
        if (invitation.generation != generation)
            return false;
        invitation.state = accept ? invite::State::Imported : invite::State::Rejected;
        return true;
    }
    const bool ok = endpoint->session.respond(accept, generation);
    if (endpoint->installed)
        names[2] = "Team";
    return ok;
}
