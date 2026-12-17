#pragma once
#include "Language.h"
#include <algorithm>
#include <cstring>

namespace flipctl
{
struct Translation {
    const char *english;
    const char *localized[languages.size() - 1];
};

// Columns follow the language picker, sorted by the English source label.
inline constexpr Translation translations[] = {
#include "locales/strings.inc"
};

inline const char *trStatic(Language language, const char *text)
{
    if (!text || language == Language::English || unsigned(language) >= languages.size())
        return text;
    auto match = std::lower_bound(std::begin(translations), std::end(translations), text,
                                  [](const Translation &row, const char *key) { return std::strcmp(row.english, key) < 0; });
    return match != std::end(translations) && std::strcmp(text, match->english) == 0 ? match->localized[unsigned(language) - 1]
                                                                                     : text;
}
} // namespace flipctl
