#pragma once
#include <cstdint>
#include <string_view>

namespace flipctl
{
class AccessGate
{
    uint32_t failedAt = 0, authenticatedAt = 0;
    unsigned failures = 0;
    bool screenOpen = false;
    mutable bool settingsOpen = false;

  public:
    static bool validPin(std::string_view value)
    {
        return value.size() == 6 && value != "000000" && value.find_first_not_of("0123456789") == value.npos;
    }
    bool screenLocked(bool enabled) const { return enabled && !screenOpen; }
    bool settingsLocked(bool enabled, uint32_t now) const
    {
        if (settingsOpen && now - authenticatedAt > 120000)
            settingsOpen = false;
        return enabled && !settingsOpen;
    }
    bool paused(uint32_t now) const { return failures >= 3 && now - failedAt < 30000; }
    void authorized(uint32_t now)
    {
        screenOpen = settingsOpen = true;
        authenticatedAt = now;
        failures = 0;
    }
    void sleep() { screenOpen = settingsOpen = false; }

    bool verify(std::string_view value, uint32_t expected, uint32_t now, bool screen)
    {
        if (paused(now))
            return false;
        uint32_t supplied = 0;
        if (validPin(value))
            for (char c : value)
                supplied = supplied * 10 + c - '0';
        if (!expected || supplied != expected) {
            failedAt = now;
            ++failures;
            return false;
        }
        failures = 0;
        if (screen)
            screenOpen = true;
        else {
            settingsOpen = true;
            authenticatedAt = now;
        }
        return true;
    }
};
} // namespace flipctl
