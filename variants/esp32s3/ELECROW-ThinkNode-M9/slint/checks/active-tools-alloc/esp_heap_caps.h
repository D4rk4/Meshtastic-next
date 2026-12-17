#pragma once
#include <cstdlib>
extern bool failPsram;
extern size_t storageBytes;
extern size_t largestAllocation;
extern unsigned allocationAttempts, deallocations;
constexpr int MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
inline void *heap_caps_malloc(size_t size, int)
{
    ++allocationAttempts;
    storageBytes = size;
    if (size > largestAllocation)
        largestAllocation = size;
    return failPsram ? nullptr : std::malloc(size);
}
inline void heap_caps_free(void *ptr)
{
    ++deallocations;
    std::free(ptr);
}
