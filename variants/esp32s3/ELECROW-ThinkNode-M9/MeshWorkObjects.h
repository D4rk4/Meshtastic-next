#pragma once
#include "MeshWorkProtocol.h"
#include <memory>
#include <string>

namespace flipctl::meshwork::wire
{
enum class Progress { Ignore, Advanced, Complete, Invalid };
#if M9_MW32
class DreStore;
#endif

class Objects
{
    struct Workspace;
    struct Partial;
    Workspace *work = nullptr;
    uint64_t mask = 0;
    uint16_t length = 0;
    uint8_t method = 0, count = 0, received = 0;
    bool full = false, verified = false;
#if M9_MW32
    DreStore *dre = nullptr;
    uint32_t dreOwn = 0, dreGateway = 0;
    uint8_t dreKey[32]{};
    bool dreTried = false;
#endif

    bool decode();
    void restart(bool literal);

  public:
    static constexpr size_t LIMIT = 8192, SLOTS = 128, BUDGET = 128 * 1024;
    Objects() = default;
    Objects(const Objects &) = delete;
    Objects &operator=(const Objects &) = delete;
    ~Objects();
    void clear();
    bool openDre(uint32_t own, uint32_t gateway, const uint8_t *key32);
    bool retryDre(uint32_t own, uint32_t gateway, const uint8_t *key32);
    bool dreAvailable() const;
    bool dreRecovery() const;
    bool fullRequested() const { return full; }
    size_t cacheBytes() const;
    bool begin(const Frame &plain, Frame &packet, const Frame *retry = nullptr);
    using Saved = std::unique_ptr<Partial, void (*)(Partial *)>;
    bool activeRequest(const Frame &packet) const;
    bool save(Saved &saved) const;
    void restore(Saved &saved);
    Progress append(const uint8_t *p, size_t size);
    bool repair(Frame &packet, bool selective);
    bool resume(Frame &packet, bool forceFull = false);
    bool hasTail() const { return length != 0; }
    void accept();
    void refresh(uint32_t task, const Versions &versions);
    void invalidate(uint32_t task);
    bool cached(uint8_t op, uint32_t task, std::string &out);
    uint8_t parts() const { return count; }
    uint8_t done() const { return received; }
    uint32_t task() const;
    uint8_t state() const;
    const uint8_t *data() const;
    size_t size() const;
};
} // namespace flipctl::meshwork::wire
