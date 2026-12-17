#pragma once
#include <cstdint>
#include <cstring>
#include <string_view>

namespace flipctl
{
struct IdentityFile {
    static constexpr std::string_view header = "config:\n  security:\n      privateKey: base64:";
    static constexpr std::string_view separator = "\n      publicKey: base64:";
    static constexpr size_t length = header.size() + separator.size() + 89;
    uint8_t bytes[length + 1]{};
    uint8_t secret[32]{}, pub[32]{};

    ~IdentityFile()
    {
        volatile uint8_t *p = reinterpret_cast<volatile uint8_t *>(this);
        for (size_t i = 0; i < sizeof(*this); ++i)
            p[i] = 0;
    }
    template <class Encode> bool make(const uint8_t *a, const uint8_t *b, Encode encode)
    {
        auto *pos = bytes;
        memcpy(pos, header.data(), header.size());
        pos += header.size();
        if (!encode(pos, a))
            return false;
        pos += 44;
        memcpy(pos, separator.data(), separator.size());
        if (!encode(pos + separator.size(), b))
            return false;
        bytes[length - 1] = '\n';
        return true;
    }
    template <class Decode> bool parse(size_t size, Decode decode)
    {
        if (size != length || bytes[length - 1] != '\n' || memcmp(bytes, header.data(), header.size()) ||
            memcmp(bytes + header.size() + 44, separator.data(), separator.size()))
            return false;
        return decode(secret, bytes + header.size()) && decode(pub, bytes + length - 45);
    }
};
} // namespace flipctl
