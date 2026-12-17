#pragma once
#include <array>
#include <cstdint>

namespace flipctl
{
// The MUI 320x240 picker order differs from DeviceUIConfig.language on the wire.
enum class Language : uint8_t {
    English,
    Azerbaijani,
    Bulgarian,
    Czech,
    Danish,
    German,
    Greek,
    Spanish,
    French,
    Italian,
    Hungarian,
    Dutch,
    Norwegian,
    Polish,
    Portuguese,
    Russian,
    Slovenian,
    Serbian,
    Finnish,
    Swedish,
    Turkish,
    Ukrainian
};
struct Locale {
    const char *code;
    const char *name;
    uint8_t wire;
};
inline constexpr std::array<Locale, 22> languages{{
    {"en", "English", 0},  {"az", "Azərbaycan", 21},  {"bg", "български", 17}, {"cs", "Čeština", 18},    {"da", "Dansk", 19},
    {"de", "Deutsch", 2},  {"el", "Ελληνικά", 13},    {"es", "Español", 5},    {"fr", "Français", 1},    {"it", "Italiano", 3},
    {"hu", "Magyar", 20},  {"nl", "Nederlands", 12},  {"no", "Norsk", 14},     {"pl", "Polski", 8},      {"pt", "Português", 4},
    {"ru", "Русский", 11}, {"sl", "Slovenščina", 15}, {"sr", "Srpski", 10},    {"fi", "Suomalainen", 7}, {"sv", "Svenska", 6},
    {"tr", "Türkçe", 9},   {"uk", "Українська", 16},
}};

constexpr Language languageFromWire(unsigned wire)
{
    for (unsigned i = 0; i < languages.size(); ++i)
        if (languages[i].wire == wire)
            return Language(i);
    return Language::English;
}

constexpr const Locale &localeInfo(Language lang)
{
    const unsigned i = unsigned(lang);
    return languages[i < languages.size() ? i : 0];
}
} // namespace flipctl
