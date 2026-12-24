#pragma once
#include <cstddef>
#include <cstdint>

namespace flipctl::meshwork::wire
{
// Storage callbacks are serialized by the receiver and must honor capacity.
struct DreAccess {
    void *context;
    size_t (*get)(void *, const uint8_t *, uint8_t *, size_t);
    bool (*put)(void *, const uint8_t *, const uint8_t *, size_t);
};

// Input and output must not overlap. Every successful stream has a reference.
bool decodeDre(const uint8_t *input, size_t inputSize, uint8_t *out, size_t outputSize, const DreAccess &cache);
void seedDre(const uint8_t *data, size_t size, const DreAccess &cache);
} // namespace flipctl::meshwork::wire
