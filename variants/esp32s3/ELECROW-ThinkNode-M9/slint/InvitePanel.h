#pragma once
#include "../FlipCtl.h"
#include "ListFrame.h"
#include "ProfileArt.h"

namespace flipctl
{
class InvitePanel
{
    using State = invite::State;
    using Error = invite::Error;
    enum class Step { Target, Compare, Offer, Review, Result };
    Mesh &mesh;
    unsigned slot;
    uint32_t peer = 0;
    uint64_t generation = 0, reviewed = 0;
    std::string channelName;
    bool incoming;
    bool contact = false, forget = false;
    Step step;
    std::string mine, theirs;
    const char *failure = nullptr;
    mutable uint32_t painted = 0;
    mutable bool moving = false;

    const char *label(uint32_t id) const
    {
        const auto &nodes = mesh.nodes();
        const auto it = nodes.find(id);
        return it == nodes.end() ? "?" : it->second.user.short_name;
    }

    void advance(bool reverse)
    {
        const auto own = mesh.status().own;
        const auto &nodes = mesh.nodes();
        if (nodes.empty()) {
            peer = 0;
            return;
        }
        auto it = peer ? nodes.find(peer) : nodes.end();
        peer = 0;
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (reverse) {
                if (it == nodes.begin())
                    it = nodes.end();
                --it;
            } else if (it == nodes.end() || ++it == nodes.end())
                it = nodes.begin();
            const auto &node = it->second;
            if (node.id != own && node.hasKey && !node.hasBadKey && !node.unmessagable) {
                peer = node.id;
                return;
            }
        }
    }

    void preview()
    {
        if (!incoming) {
            reviewed = mesh.inviteRevision(slot);
            if (const auto *name = mesh.channelName(slot))
                channelName = name;
        }
        if (!peer || !mesh.inviteFingerprints(peer, mine, theirs)) {
            failure = "Peer key unavailable";
            step = Step::Result;
            return;
        }
        step = mesh.inviteVerified(peer) ? (incoming ? Step::Review : Step::Offer) : Step::Compare;
    }

    bool sameKey() const
    {
        std::string local, remote;
        return mesh.inviteFingerprints(peer, local, remote) && mine == local && theirs == remote;
    }

    static const char *result(const invite::View &v)
    {
        switch (v.state) {
        case State::Waiting:
            return "Awaiting import";
        case State::Imported:
            return v.incoming ? "Channel saved" : "Import confirmed";
        case State::Rejected:
            return "Invite declined";
        case State::Timeout:
            return "No confirmation";
        default:
            break;
        }
        switch (v.error) {
        case Error::Unverified:
            return "Verify both keys";
        case Error::InvalidChannel:
            return "Check channel";
        case Error::InheritedKey:
            return "Inherited key";
        case Error::NoSlot:
            return "No free slot";
        case Error::Conflict:
            return "Name conflict";
        case Error::Duplicate:
            return "Already joined";
        case Error::Incompatible:
            return "LoRa mismatch";
        case Error::Transport:
            return "Send failed";
        case Error::Storage:
            return "Save failed";
        case Error::Busy:
            return "Invite pending";
        case Error::ChangedChannel:
            return "Channel changed";
        case Error::ChangedKey:
            return "Key changed";
        default:
            return "Unavailable";
        }
    }

  public:
    InvitePanel(Mesh &m, unsigned index, bool receiving) : mesh(m), slot(index), incoming(receiving), step(Step::Target)
    {
        if (incoming) {
            const auto view = mesh.inviteStatus();
            peer = view.peer;
            generation = view.generation;
            channelName = view.channel;
            preview();
        } else if (mesh.inviteStatus().state == State::Waiting) {
            peer = mesh.inviteStatus().peer;
            step = Step::Result;
        } else
            advance(false);
    }

    InvitePanel(Mesh &m, uint32_t id)
        : mesh(m), slot(0), peer(id), incoming(false), contact(true), forget(m.inviteVerified(id)), step(Step::Compare)
    {
        if (!mesh.inviteFingerprints(peer, mine, theirs)) {
            failure = "Peer key unavailable";
            step = Step::Result;
        }
    }

    bool key(Key k)
    {
        if (k.code == Escape || k.code == Left) {
            if (incoming && step != Step::Result)
                mesh.inviteRespond(false, generation);
            return false;
        }
        if (step == Step::Target) {
            if (k.code == Up || k.code == Down)
                advance(k.code == Up);
            if (k.code == Enter && peer)
                preview();
            return true;
        }
        if (step == Step::Result)
            return k.code != Enter;
        if (k.code != Enter || !k.held)
            return true;
        if (!sameKey()) {
            failure = "Key changed";
            step = Step::Result;
        } else if (contact) {
            if (forget)
                failure = mesh.inviteForget(peer) ? "Trust removed" : "Save failed";
            else
                failure = mesh.inviteVerify(peer, mine, theirs) ? "Key verified" : "Cannot verify key";
            step = Step::Result;
        } else if (step == Step::Compare) {
            if (!mesh.inviteVerify(peer, mine, theirs)) {
                failure = "Cannot verify key";
                step = Step::Result;
            } else
                step = incoming ? Step::Review : Step::Offer;
        } else {
            if (!mesh.inviteVerified(peer))
                failure = "Key changed";
            else if (incoming) {
                const auto view = mesh.inviteStatus();
                if (view.state != State::Incoming || view.peer != peer || generation != view.generation)
                    failure = "Invite expired";
                else if (!mesh.inviteRespond(true, generation) && mesh.inviteStatus().state == State::Imported)
                    failure = "Saved / reply failed";
            } else if (mesh.inviteRevision(slot) != reviewed)
                failure = "Channel changed";
            else if (!mesh.inviteStart(slot, peer, reviewed) && mesh.inviteStatus().state != State::Error)
                failure = "Send failed";
            step = Step::Result;
        }
        return true;
    }

    void draw(slint::ListFrame &p) const
    {
        const auto view = mesh.inviteStatus();
        const auto tr = [&](const char *v) { return trStatic(p.language, v); };
        const auto target = std::string(label(peer));
        char id[16];
        snprintf(id, sizeof(id), "!%08x", unsigned(peer));
        p.title(tr(contact ? "Invite trust" : incoming ? "Channel invite" : "Share via mesh"), "PKI");
        moving = !failure && step == Step::Result && view.state == State::Waiting;
        const auto *channel = step == Step::Target   ? mesh.channelName(slot)
                              : !channelName.empty() ? channelName.c_str()
                                                     : view.channel;
        const bool expired = incoming && step != Step::Result && (view.state != State::Incoming || generation != view.generation);
        const auto *title = expired                 ? tr("Invite expired")
                            : step == Step::Result  ? tr(failure ? failure : result(view))
                            : step == Step::Compare ? tr(forget ? "Trusted device" : "Verify both keys")
                            : step == Step::Review  ? tr("Import channel?")
                            : step == Step::Target  ? tr("Choose recipient")
                                                    : tr("Send invitation?");
        p.box(6, 37, 308, 56, INK, 7);
        p.box(120, 45, 1, 40, AMBER);
        p.text(129, 40, 178, title, 20, AMBER);
        p.text(129, 68, 178, peer ? target + "   " + id : tr("No eligible nodes"), 14, AMBER);
        if (step == Step::Compare || contact) {
            p.frame.mode = slint::Work;
            if (step == Step::Result) {
                p.text(10, 125, 300, tr("Invite trust"), 20, INK, Align::Center);
                p.footer("Back", "", "", "Close");
                return;
            }
            p.text(9, 96, 301, tr(forget ? "Hold to remove trust" : "Compare on both devices"), 14);
            auto fingerprint = [&](int y, const std::string &name, const std::string &hash) {
                p.text(9, y, 46, name, 14);
                for (unsigned i = 0; i < 8 && 4 * i < hash.size(); ++i)
                    p.text(60 + (i % 4) * 61, y + int(i / 4) * 21, 59, hash.substr(4 * i, 4), 14);
            };
            fingerprint(118, tr("Me"), mine);
            fingerprint(168, target, theirs);
            p.footer("Cancel", "", "", forget ? "Hold: Forget" : "Hold: Match");
            return;
        }
        if (step == Step::Target) {
            p.row(99, 34, true, icons::Node, peer ? target : tr("No peers"), peer ? id : "");
            p.row(133, 34, false, icons::Channel, tr("Channel"), channel ? channel : "--");
            p.row(167, 34, false, icons::Lock, tr("Encryption"), "PKI");
            p.footer("Back", "Up", "Down", "Review");
            return;
        }
        p.row(99, 34, true, icons::Channel, tr("Channel"), channel && *channel ? channel : "--");
        if (incoming && view.slot < 8)
            p.row(133, 34, false, profile_art::Download, tr("Secondary slot"), "CH " + std::to_string(view.slot));
        else
            p.row(133, 34, false, icons::Lock, tr("Encryption"), "PKI");
        p.row(167, 34, false, profile_art::Hops, "LoRa", tr("Unchanged"));
        if (step == Step::Result || expired)
            p.footer("Back", "", "", "Close");
        else
            p.footer(incoming ? "Decline" : "Back", "", "", incoming ? "Hold: Import" : "Hold: Send");
    }
    bool animate(uint32_t now) const { return moving && now - painted >= 200; }
    void paint(Raster &out) const
    {
        painted = ticks();
        profile_art::Picture{}.paint(out, profile_art::Scene::Invite, (painted / 200) % 12, moving, false);
    }
};
} // namespace flipctl
