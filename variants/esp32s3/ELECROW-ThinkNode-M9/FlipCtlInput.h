#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace flipctl
{
enum KeyCode : uint32_t {
    Backspace = 8,
    Enter = 13,
    Escape = 27,
    Left = 0xb4,
    Up,
    Down,
    Right,
    CHAT_KEY = 0x100,
    HOME_KEY,
    REPLY_KEY,
    PING_KEY,
    MAP_KEY,
    GPS_KEY,
    Diacritic
};

struct Key {
    uint32_t code;
    bool held = false;
};

// One event byte from register 1 on either revision of the M9 keyboard.
inline Key decodeKey(uint8_t raw)
{
    if (raw >= 0x81 && raw <= 0x85)
        return {CHAT_KEY + raw - 0x81};
    switch (raw) {
    case 0x86:
        return {Escape};
    case 0x87:
        return {GPS_KEY};
    case 0x88:
        return {Diacritic};
    case 0x89:
        return {Backspace, true};
    case 0xa3:
        return {Enter, true};
    default:
        if (raw == Backspace || raw == Enter || raw == Escape || (raw >= Left && raw <= Right) || (raw >= 32 && raw < 127))
            return {raw};
        return {0};
    }
}

inline size_t nextChar(std::string_view text, size_t at)
{
    if (at < text.size())
        ++at;
    while (at < text.size() && (uint8_t(text[at]) & 0xc0) == 0x80)
        ++at;
    return at;
}

struct Editor {
    static constexpr size_t limit = 220;
    std::string text;
    size_t cursor = 0; // byte offset at a UTF-8 boundary

    void set(const std::string &s)
    {
        text = s;
        cursor = text.size();
    }
    void left()
    {
        if (cursor)
            --cursor;
        while (cursor && (uint8_t(text[cursor]) & 0xc0) == 0x80)
            --cursor;
    }
    void right() { cursor = nextChar(text, cursor); }
    void erase()
    {
        size_t end = cursor;
        left();
        text.erase(cursor, end - cursor);
    }
    bool insert(const std::string &s)
    {
        if (text.size() + s.size() > limit)
            return false;
        text.insert(cursor, s);
        cursor += s.size();
        return true;
    }
    void rotate()
    {
        if (!cursor)
            return;
        const size_t end = cursor;
        left();
        const auto prev = text.substr(cursor, end - cursor);
        for (const std::string group : {"cčć", "CČĆ", "sš", "SŠ", "zž", "ZŽ", "dđ", "DĐ", "её", "ЕЁ"}) {
            const size_t pos = group.find(prev);
            if (pos == std::string::npos)
                continue;
            const size_t i = (pos + prev.size()) % group.size();
            const auto next = group.substr(i, nextChar(group, i) - i);
            if (text.size() - prev.size() + next.size() <= limit) {
                text.replace(cursor, prev.size(), next);
                cursor += next.size();
                return;
            }
        }
        cursor = end;
    }
};
uint32_t ticks();
inline uint32_t elapsed(uint32_t start)
{
    return ticks() - start;
}
} // namespace flipctl
