#pragma once

#if defined(M9_MW32) && M9_MW32

#include <stddef.h>
#include <stdint.h>

namespace flipctl::meshwork::wire
{

// Persistent, disposable content-addressed cache. One owner must serialize
// calls. The card must already be mounted; this class never mounts or formats
// it. An unavailable card or missing PSRAM disables the cache.
//
// The cache holds up to 512 blocks of 20..384 bytes in one bounded file. A
// tag is the first 16 bytes of SHA-256(block). The cache belongs to one
// (own node, gateway, key) tuple; changing the tuple starts a new epoch.
// Blocks are stored as plaintext; the key identifies the cache and does not
// encrypt its contents. The returned epoch pointer is valid until close/open.
//
// On non-ESP hosts the same on-disk logic is opt-in: set MESHWORK_M9_SD to
// an existing directory. No directory is created, and an unset or invalid
// value disables the cache. This is a simulator/test backend, not real SD.
class DreStore
{
  public:
    DreStore() = default;
    ~DreStore();
    DreStore(const DreStore &) = delete;
    DreStore &operator=(const DreStore &) = delete;

    bool open(uint32_t own, uint32_t gateway, const uint8_t *key32);
    void close();
    // In-memory accessor. Removal or replacement is detected by the next
    // get/put, which then makes epoch() return nullptr until reopened.
    const uint8_t *epoch() const;
    size_t get(const uint8_t *tag16, uint8_t *dst, size_t capacity);
    bool put(const uint8_t *tag16, const uint8_t *data, size_t size);

  private:
    struct Impl;
    Impl *impl_ = nullptr;
};

} // namespace flipctl::meshwork::wire

#endif
