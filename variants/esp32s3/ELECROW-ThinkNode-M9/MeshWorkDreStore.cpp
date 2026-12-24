#include "MeshWorkDreStore.h"

#if defined(M9_MW32) && M9_MW32

#include <SHA256.h>
#include <cstdlib>
#include <cstring>
#include <new>

#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32) || defined(ARCH_ESP32)
#define DRE_ESP32 1
#include "SPILock.h"
#include <SD.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#else
#define DRE_ESP32 0
#include <cerrno>
#include <cstdio>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace flipctl::meshwork::wire
{
namespace
{
constexpr size_t TAG = 16, EPOCH = 8, KEY = 32;
constexpr size_t MIN_BLOCK = 20, MAX_BLOCK = 384, SLOTS = 512;
constexpr size_t HEADER = 64, RECORD = 432, RECORD_DATA = 26, RECORD_HASH = 410;
constexpr size_t FILE_LIMIT = HEADER + SLOTS * RECORD;
constexpr char CACHE_PATH[] = "/meshwork-dre-v1.dat";
constexpr uint8_t MAGIC[8] = {'M', 'W', 'D', 'R', 'E', '0', '1', 0};

void hash(const void *p, size_t n, uint8_t *out, size_t outSize)
{
    SHA256 sha;
    sha.update(p, n);
    sha.finalize(out, outSize);
}

void set16(uint8_t *p, uint16_t n)
{
    p[0] = uint8_t(n);
    p[1] = uint8_t(n >> 8);
}

void set32(uint8_t *p, uint32_t n)
{
    for (unsigned i = 0; i != 4; ++i)
        p[i] = uint8_t(n >> (8 * i));
}

void set64(uint8_t *p, uint64_t n)
{
    for (unsigned i = 0; i != 8; ++i)
        p[i] = uint8_t(n >> (8 * i));
}

uint16_t get16(const uint8_t *p)
{
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

uint64_t get64(const uint8_t *p)
{
    uint64_t n = 0;
    for (unsigned i = 0; i != 8; ++i)
        n |= uint64_t(p[i]) << (8 * i);
    return n;
}

void identity(uint32_t own, uint32_t gateway, const uint8_t *key, uint8_t *out)
{
    static constexpr uint8_t domain[] = "meshwork-m9-dre-cache-v1";
    uint8_t nodes[8];
    set32(nodes, own);
    set32(nodes + 4, gateway);
    SHA256 sha;
    sha.update(domain, sizeof(domain));
    sha.update(nodes, sizeof(nodes));
    sha.update(key, KEY);
    sha.finalize(out, KEY);
}

bool zero(const uint8_t *p, size_t n)
{
    uint8_t v = 0;
    for (size_t i = 0; i != n; ++i)
        v |= p[i];
    return v == 0;
}

bool randomEpoch(uint8_t *out)
{
#if DRE_ESP32
    esp_fill_random(out, EPOCH);
    return !zero(out, EPOCH);
#else
    FILE *f = std::fopen("/dev/urandom", "rb");
    if (!f)
        return false;
    bool ok = std::fread(out, 1, EPOCH, f) == EPOCH;
    ok = std::fclose(f) == 0 && ok;
    return ok && !zero(out, EPOCH);
#endif
}

void *reserveBytes(size_t n)
{
#if DRE_ESP32
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return std::malloc(n);
#endif
}

enum class Inspection { Missing, Found, Error };

#if DRE_ESP32
// Every operation takes the existing shared bus lock with a timeout. No lock
// spans the scan, a SHA-256 computation, or more than one small file access.
class Bus
{
  public:
    Bus() : locked_(spiLock && spiLock->lock(25)) {}
    ~Bus()
    {
        if (locked_)
            spiLock->unlock();
    }
    explicit operator bool() const { return locked_; }

  private:
    bool locked_;
};

class Backend
{
  public:
    bool configure() { return true; }

    Inspection inspect(uint8_t *header, size_t &size)
    {
        Bus bus;
        if (!bus || SD.cardType() == CARD_NONE)
            return Inspection::Error;
        File f = SD.open(path(), FILE_READ);
        if (!f)
            return SD.exists(path()) ? Inspection::Error : Inspection::Missing;
        if (f.isDirectory()) {
            f.close();
            return Inspection::Error;
        }
        size = f.size();
        std::memset(header, 0, HEADER);
        size_t n = f.read(header, HEADER);
        f.close();
        return n == HEADER || size < HEADER ? Inspection::Found : Inspection::Error;
    }

    bool create(const uint8_t *header)
    {
        Bus bus;
        if (!bus || SD.cardType() == CARD_NONE)
            return false;
        File f = SD.open(path(), FILE_WRITE);
        if (!f || f.isDirectory()) {
            if (f)
                f.close();
            return false;
        }
        bool ok = f.write(header, HEADER) == HEADER;
        f.flush();
        f.close();
        return ok;
    }

    bool read(const uint8_t *header, uint32_t offset, uint8_t *out, size_t n)
    {
        Bus bus;
        if (!bus || SD.cardType() == CARD_NONE)
            return false;
        File f = SD.open(path(), FILE_READ);
        if (!f || f.isDirectory()) {
            if (f)
                f.close();
            return false;
        }
        uint8_t current[HEADER];
        bool ok = f.read(current, HEADER) == HEADER && std::memcmp(current, header, HEADER) == 0;
        if (ok && n)
            ok = f.seek(offset) && f.read(out, n) == n;
        f.close();
        return ok;
    }

    bool write(const uint8_t *header, uint32_t offset, const uint8_t *data, size_t n)
    {
        Bus bus;
        if (!bus || SD.cardType() == CARD_NONE)
            return false;
        File f = SD.open(path(), "r+");
        if (!f || f.isDirectory()) {
            if (f)
                f.close();
            return false;
        }
        uint8_t current[HEADER];
        bool ok = f.read(current, HEADER) == HEADER && std::memcmp(current, header, HEADER) == 0 && f.seek(offset) &&
                  f.write(data, n) == n;
        if (ok)
            f.flush();
        f.close();
        return ok;
    }

  private:
    static const char *path() { return CACHE_PATH; }
};
#else
class Backend
{
  public:
    bool configure()
    {
        const char *dir = std::getenv("MESHWORK_M9_SD");
        if (!dir || !*dir || std::strlen(dir) >= sizeof(dir_))
            return false;
        std::strcpy(dir_, dir);
        int n = std::snprintf(path_, sizeof(path_), "%s%s", dir_, CACHE_PATH);
        return n > 0 && size_t(n) < sizeof(path_) && ready();
    }

    Inspection inspect(uint8_t *header, size_t &size)
    {
        if (!ready())
            return Inspection::Error;
        struct stat st{};
        if (lstat(path_, &st) != 0)
            return errno == ENOENT ? Inspection::Missing : Inspection::Error;
        if (!S_ISREG(st.st_mode) || st.st_size < 0)
            return Inspection::Error;
        FILE *f = std::fopen(path_, "rb");
        if (!f)
            return Inspection::Error;
        size = size_t(st.st_size);
        std::memset(header, 0, HEADER);
        size_t n = std::fread(header, 1, HEADER, f);
        bool ok = !std::ferror(f);
        ok = std::fclose(f) == 0 && ok;
        return ok && (n == HEADER || size < HEADER) ? Inspection::Found : Inspection::Error;
    }

    bool create(const uint8_t *header)
    {
        if (!ready())
            return false;
        struct stat st{};
        if (lstat(path_, &st) == 0) {
            if (!S_ISREG(st.st_mode))
                return false;
        } else if (errno != ENOENT) {
            return false;
        }
        FILE *f = std::fopen(path_, "wb");
        if (!f)
            return false;
        bool ok = std::fwrite(header, 1, HEADER, f) == HEADER && std::fflush(f) == 0 && fsync(fileno(f)) == 0;
        return std::fclose(f) == 0 && ok;
    }

    bool read(const uint8_t *header, uint32_t offset, uint8_t *out, size_t n)
    {
        FILE *f = openExisting("rb");
        if (!f)
            return false;
        uint8_t current[HEADER];
        bool ok = std::fread(current, 1, HEADER, f) == HEADER && std::memcmp(current, header, HEADER) == 0;
        if (ok && n)
            ok = std::fseek(f, long(offset), SEEK_SET) == 0 && std::fread(out, 1, n, f) == n;
        return std::fclose(f) == 0 && ok;
    }

    bool write(const uint8_t *header, uint32_t offset, const uint8_t *data, size_t n)
    {
        FILE *f = openExisting("r+b");
        if (!f)
            return false;
        uint8_t current[HEADER];
        bool ok = std::fread(current, 1, HEADER, f) == HEADER && std::memcmp(current, header, HEADER) == 0 &&
                  std::fseek(f, long(offset), SEEK_SET) == 0 && std::fwrite(data, 1, n, f) == n && std::fflush(f) == 0 &&
                  fsync(fileno(f)) == 0;
        return std::fclose(f) == 0 && ok;
    }

  private:
    bool ready() const
    {
        const char *dir = std::getenv("MESHWORK_M9_SD");
        struct stat st{};
        return dir && std::strcmp(dir, dir_) == 0 && stat(dir_, &st) == 0 && S_ISDIR(st.st_mode);
    }

    FILE *openExisting(const char *mode) const
    {
        struct stat st{};
        if (!ready() || lstat(path_, &st) != 0 || !S_ISREG(st.st_mode))
            return nullptr;
        return std::fopen(path_, mode);
    }

    char dir_[PATH_MAX]{};
    char path_[PATH_MAX]{};
};
#endif

bool validHeader(const uint8_t *h, const uint8_t *id)
{
    uint8_t digest[TAG];
    hash(h, 48, digest, sizeof(digest));
    return std::memcmp(h, MAGIC, sizeof(MAGIC)) == 0 && std::memcmp(h + 8, id, KEY) == 0 && !zero(h + 40, EPOCH) &&
           std::memcmp(h + 48, digest, TAG) == 0;
}

bool validRecord(const uint8_t *r)
{
    auto n = get16(r + 8);
    if (!get64(r) || n < MIN_BLOCK || n > MAX_BLOCK)
        return false;
    uint8_t digest[TAG];
    hash(r, RECORD_HASH, digest, sizeof(digest));
    if (std::memcmp(r + RECORD_HASH, digest, TAG) != 0)
        return false;
    hash(r + RECORD_DATA, n, digest, sizeof(digest));
    return std::memcmp(r + 10, digest, TAG) == 0;
}

uint32_t slotOffset(size_t slot)
{
    return uint32_t(HEADER + slot * RECORD);
}
} // namespace

struct DreStore::Impl {
    struct Entry {
        uint8_t tag[TAG]{};
        uint64_t sequence = 0;
    };
    Backend backend;
    Entry index[SLOTS]{};
    uint8_t header[HEADER]{};
    uint8_t id[KEY]{};
    uint64_t sequence = 0;
    bool alive = false;

    bool reset()
    {
        std::memset(header, 0, sizeof(header));
        std::memcpy(header, MAGIC, sizeof(MAGIC));
        std::memcpy(header + 8, id, KEY);
        if (!randomEpoch(header + 40))
            return false;
        hash(header, 48, header + 48, TAG);
        if (!backend.create(header) || !backend.read(header, 0, nullptr, 0))
            return false;
        for (auto &entry : index)
            entry = {};
        sequence = 0;
        alive = true;
        return true;
    }

    bool validateMedia()
    {
        if (!alive)
            return false;
        if (!backend.read(header, 0, nullptr, 0))
            alive = false;
        return alive;
    }
};

DreStore::~DreStore()
{
    close();
}

bool DreStore::open(uint32_t own, uint32_t gateway, const uint8_t *key32)
{
    close();
    if (!key32)
        return false;
    void *memory = reserveBytes(sizeof(Impl));
    if (!memory)
        return false;
    impl_ = new (memory) Impl();
    if (!impl_->backend.configure()) {
        close();
        return false;
    }
    identity(own, gateway, key32, impl_->id);
    size_t size = 0;
    auto result = impl_->backend.inspect(impl_->header, size);
    if (result == Inspection::Error) {
        close();
        return false;
    }
    if (result == Inspection::Missing || size < HEADER || size > FILE_LIMIT || !validHeader(impl_->header, impl_->id)) {
        if (impl_->reset())
            return true;
        close();
        return false;
    }
    impl_->alive = true;
    uint8_t record[RECORD];
    const size_t completeSlots = (size - HEADER) / RECORD;
    for (size_t i = 0; i != completeSlots; ++i) {
        if (!impl_->backend.read(impl_->header, slotOffset(i), record, sizeof(record))) {
            close();
            return false;
        }
        if (!validRecord(record))
            continue;
        auto &entry = impl_->index[i];
        std::memcpy(entry.tag, record + 10, TAG);
        entry.sequence = get64(record);
        if (entry.sequence > impl_->sequence)
            impl_->sequence = entry.sequence;
    }
    return true;
}

void DreStore::close()
{
    if (impl_) {
        impl_->~Impl();
        std::free(impl_);
        impl_ = nullptr;
    }
}

const uint8_t *DreStore::epoch() const
{
    return impl_ && impl_->alive ? impl_->header + 40 : nullptr;
}

size_t DreStore::get(const uint8_t *tag16, uint8_t *dst, size_t capacity)
{
    if (!impl_ || !impl_->alive || !tag16 || !dst)
        return 0;
    size_t slot = SLOTS;
    for (size_t i = 0; i != SLOTS; ++i) {
        const auto &entry = impl_->index[i];
        if (entry.sequence && std::memcmp(entry.tag, tag16, TAG) == 0 &&
            (slot == SLOTS || entry.sequence > impl_->index[slot].sequence))
            slot = i;
    }
    if (slot == SLOTS) {
        impl_->validateMedia();
        return 0;
    }
    uint8_t record[RECORD];
    if (!impl_->backend.read(impl_->header, slotOffset(slot), record, sizeof(record))) {
        impl_->alive = false;
        return 0;
    }
    auto &entry = impl_->index[slot];
    if (!validRecord(record) || get64(record) != entry.sequence || std::memcmp(record + 10, tag16, TAG) != 0) {
        entry = {};
        return 0;
    }
    auto n = get16(record + 8);
    if (capacity < n)
        return 0;
    std::memcpy(dst, record + RECORD_DATA, n);
    return n;
}

bool DreStore::put(const uint8_t *tag16, const uint8_t *data, size_t size)
{
    if (!impl_ || !impl_->alive || !tag16 || !data || size < MIN_BLOCK || size > MAX_BLOCK)
        return false;
    uint8_t digest[TAG];
    hash(data, size, digest, sizeof(digest));
    if (std::memcmp(digest, tag16, TAG) != 0)
        return false;
    // Never wrap or truncate media if an exhausted sequence is encountered.
    if (impl_->sequence == UINT64_MAX) {
        impl_->alive = false;
        return false;
    }
    size_t slot = SLOTS;
    bool existing = false;
    for (size_t i = 0; i != SLOTS; ++i) {
        if (impl_->index[i].sequence && std::memcmp(impl_->index[i].tag, tag16, TAG) == 0) {
            slot = i;
            existing = true;
            break;
        }
        if (slot == SLOTS || impl_->index[i].sequence < impl_->index[slot].sequence)
            slot = i;
    }
    uint8_t record[RECORD];
    if (existing) {
        if (!impl_->backend.read(impl_->header, slotOffset(slot), record, sizeof(record))) {
            impl_->alive = false;
            return false;
        }
        if (validRecord(record) && get64(record) == impl_->index[slot].sequence && get16(record + 8) == size &&
            std::memcmp(record + 10, tag16, TAG) == 0 && std::memcmp(record + RECORD_DATA, data, size) == 0)
            return true; // Repeated content must not rewrite a healthy SD slot.
    }
    std::memset(record, 0, sizeof(record));
    const auto sequence = ++impl_->sequence;
    set64(record, sequence);
    set16(record + 8, uint16_t(size));
    std::memcpy(record + 10, tag16, TAG);
    std::memcpy(record + RECORD_DATA, data, size);
    hash(record, RECORD_HASH, record + RECORD_HASH, TAG);
    impl_->index[slot] = {};
    if (!impl_->backend.write(impl_->header, slotOffset(slot), record, sizeof(record))) {
        impl_->alive = false;
        return false;
    }
    if (!impl_->backend.read(impl_->header, slotOffset(slot), record, sizeof(record)) || !validRecord(record) ||
        get64(record) != sequence || get16(record + 8) != size || std::memcmp(record + 10, tag16, TAG) != 0 ||
        std::memcmp(record + RECORD_DATA, data, size) != 0) {
        impl_->alive = false;
        return false;
    }
    auto &entry = impl_->index[slot];
    std::memcpy(entry.tag, tag16, TAG);
    entry.sequence = sequence;
    return true;
}

} // namespace flipctl::meshwork::wire

#endif
