#pragma once

#include "FlipCtlPaint.h"
#include <array>
#include <string_view>

namespace flipctl::meshwork
{
struct TextPage {
    std::string_view text;
    bool more;
};

inline std::string_view visibleSuffix(std::string_view text, int width, int height)
{
    while (wrappedPrefix(text, width, height) < text.size())
        text.remove_prefix(nextChar(text, 0));
    return text;
}

class TextPager
{
    struct Span {
        size_t start = 0, end = 0;
    };
    static constexpr unsigned CAPACITY = 32;
    std::array<Span, CAPACITY> spans{};
    const char *data = nullptr;
    size_t length = 0;
    int width = 0, height = 0;
    unsigned first = 0, count = 0;

  public:
    // Reset when text changes without changing its backing address or size.
    void reset()
    {
        data = nullptr;
        length = 0;
        width = height = 0;
        first = count = 0;
    }

    TextPage page(std::string_view text, int w, int h, unsigned index)
    {
        if (data != text.data() || length != text.size() || width != w || height != h) {
            reset();
            data = text.data();
            length = text.size();
            width = w;
            height = h;
        }
        if (count && index < first)
            first = count = 0;
        while (!count || index - first >= count) {
            const auto prior = count ? spans[(first + count - 1) % CAPACITY] : Span{};
            if (count && (prior.end == length || prior.end == prior.start))
                break;
            const size_t start = count ? prior.end : 0;
            const size_t end = start + wrappedPrefix(text.substr(start), width, height);
            const unsigned next = first + count;
            if (count == CAPACITY) {
                ++first;
                --count;
            }
            spans[next % CAPACITY] = {start, end};
            ++count;
        }
        const auto span = spans[std::min(index, first + count - 1) % CAPACITY];
        return {text.substr(span.start, span.end - span.start), span.end < length};
    }
};
} // namespace flipctl::meshwork
