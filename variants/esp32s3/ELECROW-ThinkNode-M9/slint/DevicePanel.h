#pragma once
#include "../FlipCtl.h"
#include "ListFrame.h"
#include "ProfileArt.h"

namespace flipctl
{
class DevicePanel
{
    Mesh &mesh;
    bool storage;
    PowerPolicy original, draft;
    unsigned row = 0;
    const char *feedback = nullptr;
    mutable bool moving = false, saved = false;
    mutable unsigned level = 0;
    mutable uint32_t painted = 0;

    static std::string interval(uint32_t seconds)
    {
        if (!seconds)
            return "Default";
        return seconds % 60 ? std::to_string(seconds) + " s" : std::to_string(seconds / 60) + " min";
    }
    static void cycle(uint32_t &value, int delta)
    {
        const int n = int(std::size(policySeconds));
        const int i = std::find(std::begin(policySeconds), std::end(policySeconds), value) - std::begin(policySeconds);
        value = policySeconds[(i == n ? 0 : (i + delta + n) % n)];
    }
    static std::string zone(int q)
    {
        if (q == UNKNOWN_ZONE)
            return "Device rule";
        auto text = offsetRule(q);
        if (q)
            text[3] = q > 0 ? '+' : '-';
        return text;
    }
    void change(int delta)
    {
        switch (row) {
        case 0:
            draft.saving = !draft.saving;
            break;
        case 1:
            cycle(draft.lightSleep, delta);
            break;
        case 2:
            cycle(draft.shutdown, delta);
            break;
        case 3:
            if (draft.zone == UNKNOWN_ZONE)
                draft.zone = 0;
            else
                draft.zone = (draft.zone + 48 + delta + 105) % 105 - 48;
            break;
        }
    }
    const char *history(JournalHealth state) const
    {
        switch (state) {
        case JournalHealth::Saved:
            return "History saved";
        case JournalHealth::Writing:
            return "Saving history";
        case JournalHealth::Starting:
            return "Opening history";
        case JournalHealth::Unavailable:
            return "History unavailable";
        default:
            return "History not saved";
        }
    }

  public:
    DevicePanel(Mesh &m, bool journal) : mesh(m), storage(journal), original(m.powerPolicy()), draft(original) {}
    bool key(Key k)
    {
        feedback = nullptr;
        if (k.code == Escape)
            return false;
        if (storage) {
            if (k.code == Left)
                return false;
            if (k.code == Enter && mesh.canRetryJournal() && mesh.journalHealth() != JournalHealth::Saved)
                feedback = mesh.retryJournal() ? "Retry sent" : "Write failed";
            return true;
        }
        if (k.code == Up || k.code == Down)
            row = (row + (k.code == Up ? 3 : 1)) % 4;
        if (k.code == Left || k.code == Right)
            change(k.code == Right ? 1 : -1);
        if (k.code == Enter && draft != original) {
            if (!k.held)
                feedback = "Hold to apply";
            else if (original != mesh.powerPolicy())
                feedback = "Changed / reopen";
            else if (mesh.savePowerPolicy(draft)) {
                feedback = "Saved / restart";
                original = draft;
            } else
                feedback = "Save failed";
        }
        return true;
    }
    void draw(slint::ListFrame &p) const
    {
        const auto tr = [&](const char *v) { return trStatic(p.language, v); };
        p.box(6, 37, 308, 56, INK, 7);
        p.box(120, 45, 1, 40, AMBER);
        if (storage) {
            const auto journal = mesh.journalHealth();
            moving = journal == JournalHealth::Writing;
            saved = journal == JournalHealth::Saved;
            p.title(tr("Chat history"), feedback ? tr(feedback) : "LittleFS");
            p.text(129, 40, 177, tr(history(journal)), 20, AMBER);
            p.text(129, 68, 177, tr(mesh.canRetryJournal() ? "Internal flash" : "RAM only / keep on"), 14, AMBER);
            p.row(99, 32, true, icons::Folder, "LittleFS", tr(history(journal)));
            p.row(131, 32, false, icons::Card, "microSD", tr(mesh.cardReady() ? "Mounted" : "Not mounted"));
            p.row(163, 32, false, icons::Map, tr("Base map"), "LittleFS");
            p.footer("Back", "", "", journal == JournalHealth::Saved || !mesh.canRetryJournal() ? "" : "Retry");
            return;
        }
        const auto power = mesh.radioHealth();
        const auto status = mesh.status();
        level = status.battery ? std::clamp(std::atoi(status.battery) / 10, 0, 10) : 0;
        p.title(tr("Power and clock"), feedback ? tr(feedback) : draft == original ? "M9" : "*");
        p.text(129, 40, 177, tr(power.external ? "External power" : power.millivolts ? "Battery" : "Unknown"), 20, AMBER);
        const auto voltage = power.millivolts ? std::to_string(power.millivolts) + " mV" : "--";
        p.text(129, 68, 177, voltage + "   /   " + (status.battery ? status.battery : "--"), 14, AMBER);
        p.row(97, 30, row == 0, icons::Power, tr("Power saving"), tr(draft.saving ? "On" : "Off"));
        p.row(127, 30, row == 1, profile_art::Clock, tr("Light sleep"), interval(draft.lightSleep));
        p.row(157, 30, row == 2, icons::Restart, tr("Off after USB loss"), draft.shutdown ? interval(draft.shutdown) : tr("Off"));
        p.row(187, 30, row == 3, icons::Map, tr("UTC offset"), zone(draft.zone));
        p.footer("Back", "Left -", "Right +", "Hold: Apply");
    }
    bool animate(uint32_t now) const { return moving && now - painted >= 200; }
    void paint(Raster &out) const
    {
        painted = ticks();
        profile_art::Picture{}.paint(out, storage ? profile_art::Scene::Journal : profile_art::Scene::Power,
                                     storage ? (painted / 200) % 12 : level, moving, saved);
    }
};
} // namespace flipctl
