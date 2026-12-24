#if defined(M9_SLINT) && defined(M9_MW32) && M9_MW32
#include "MeshWorkDreCodec.h"
#include <SHA256.h>
#include <cstring>

namespace flipctl::meshwork::wire
{
namespace
{
constexpr size_t LIMIT = 8192, MIN_BLOCK = 20, MAX_BLOCK = 384, TAG = 16;

void tag(const uint8_t *data, size_t size, uint8_t *out)
{
    SHA256 hash;
    hash.update(data, size);
    hash.finalize(out, TAG);
}
} // namespace

bool decodeDre(const uint8_t *input, size_t inputSize, uint8_t *out, size_t outputSize, const DreAccess &cache)
{
    if ((!input && inputSize) || (!out && outputSize) || outputSize > LIMIT || !cache.get)
        return false;
    size_t pos = 0, written = 0;
    bool reference = false;
    while (pos < inputSize) {
        if (inputSize - pos < 2)
            return false;
        const size_t n = size_t(input[pos]) | (size_t(input[pos + 1]) << 8);
        pos += 2;
        if (n) {
            if (n > LIMIT || n > inputSize - pos || n > outputSize - written)
                return false;
            memcpy(out + written, input + pos, n);
            written += n;
            pos += n;
            continue;
        }
        if (inputSize - pos < TAG || outputSize - written < MIN_BLOCK)
            return false;
        const size_t capacity = outputSize - written < MAX_BLOCK ? outputSize - written : MAX_BLOCK;
        const size_t count = cache.get(cache.context, input + pos, out + written, capacity);
        if (count < MIN_BLOCK || count > capacity)
            return false;
        uint8_t actual[TAG];
        tag(out + written, count, actual);
        if (memcmp(actual, input + pos, TAG))
            return false;
        pos += TAG;
        written += count;
        reference = true;
    }
    return reference && written == outputSize;
}

void seedDre(const uint8_t *data, size_t size, const DreAccess &cache)
{
    if ((!data && size) || size > LIMIT || !cache.put)
        return;
    size_t start = 0;
    uint32_t h = 0;
    for (size_t i = 0; i < size; ++i) {
        h = (h << 1) + (uint32_t(data[i]) + 1U) * 0x9e3779b1U;
        const size_t n = i + 1 - start;
        if ((n >= 64 && (!(h & 127U) || n == MAX_BLOCK)) || i + 1 == size) {
            if (n >= MIN_BLOCK) {
                uint8_t digest[TAG];
                tag(data + start, n, digest);
                if (!cache.put(cache.context, digest, data + start, n))
                    return;
            }
            start = i + 1;
            h = 0;
        }
    }
}
} // namespace flipctl::meshwork::wire
#endif
