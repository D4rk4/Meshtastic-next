#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>

namespace flipctl
{
enum class JournalHealth { Starting, Writing, Saved, Unavailable, RamOnly };

class JournalMonitor
{
    uint32_t since = 0;
    JournalHealth phase = JournalHealth::Saved;

  public:
    JournalHealth observe(bool ready, bool durable, uint32_t now)
    {
        const auto current = !ready ? JournalHealth::Starting : durable ? JournalHealth::Saved : JournalHealth::Writing;
        if (phase != current) {
            phase = current;
            since = now;
        }
        if (phase == JournalHealth::Saved || now - since < 3000)
            return phase;
        return ready ? JournalHealth::RamOnly : JournalHealth::Unavailable;
    }
};

inline constexpr int UNKNOWN_ZONE = 100;
inline bool validOffset(int quarters)
{
    return quarters >= -48 && quarters <= 56;
}

// POSIX offsets use the opposite sign from the offset displayed to the user.
inline std::string offsetRule(int quarters)
{
    const auto magnitude = unsigned(quarters < 0 ? -quarters : quarters);
    auto rule = std::string(quarters < 0 ? "UTC+" : quarters ? "UTC-" : "UTC") + std::to_string(magnitude / 4);
    if (magnitude % 4)
        rule += ":" + std::to_string(magnitude % 4 * 15);
    return rule;
}

inline int parseOffset(const std::string &rule)
{
    if (rule == "UTC0" || rule == "GMT0")
        return 0;
    if (rule.size() < 5 || rule.size() > 9 || rule.compare(0, 3, "UTC") || (rule[3] != '+' && rule[3] != '-'))
        return UNKNOWN_ZONE;
    const auto quarter = -std::atoi(rule.c_str() + 3) * 4;
    for (int i = 0; i < 4; i++) {
        const int q = quarter + (rule[3] == '-' ? i : -i);
        if (validOffset(q) && offsetRule(q) == rule)
            return q;
    }
    return UNKNOWN_ZONE;
}

inline constexpr uint32_t policySeconds[] = {0, 30, 60, 120, 300, 600, 1800, 3600};
inline bool powerChoice(uint32_t seconds)
{
    for (auto value : policySeconds)
        if (value == seconds)
            return true;
    return false;
}

struct PowerPolicy {
    int zone = UNKNOWN_ZONE;
    bool saving = false;
    uint32_t shutdown = 0;
    uint32_t lightSleep = 0;
    bool operator==(const PowerPolicy &) const = default;
};

struct RadioHealth {
    float mhz = 0, utilization = 0, air = 0;
    bool external = false;
    unsigned millivolts = 0;
};
} // namespace flipctl
