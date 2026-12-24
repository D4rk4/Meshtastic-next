#pragma once
#include "MeshWorkProtocol.h"
#include <memory>
#include <string>

namespace flipctl::meshwork::wire
{
enum class Progress { Ignore, Advanced, Complete, Invalid };

class Objects
{
    struct Workspace;
    struct Partial;
    Workspace *work = nullptr;
    uint64_t mask = 0;
    uint16_t length = 0;
    uint8_t method = 0, count = 0, received = 0;
    bool full = false, verified = false;

    bool decode();
    void restart(bool literal);

  public:
    static constexpr size_t LIMIT = 8192, SLOTS = 128, BUDGET = 128 * 1024;
    Objects() = default;
    Objects(const Objects &) = delete;
    Objects &operator=(const Objects &) = delete;
    ~Objects();
    void clear();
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
