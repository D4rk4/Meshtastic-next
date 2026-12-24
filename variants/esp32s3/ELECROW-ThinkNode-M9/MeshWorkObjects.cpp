#ifdef M9_SLINT
#include "MeshWorkObjects.h"
#if M9_MW32
#include "MeshWorkDreCodec.h"
#include "MeshWorkDreStore.h"
#endif
#include <Crypto.h>
#include <SHA256.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <lgfx/utility/lgfx_miniz.h>
#include <new>
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32) || defined(ARCH_ESP32)
#include <esp_heap_caps.h>
#endif

namespace flipctl::meshwork::wire
{
namespace
{
constexpr size_t OFFSET = 14, SPAN = MAX_PACKET - OFFSET, META = 23, TAG = 16;
constexpr uint8_t LITERAL = 128, DEFLATE = 129, SAME = 130, PATCH = 131;
constexpr uint8_t SLIDE = 132, DICTIONARY = 133, BLOCK_DRE = 134;
constexpr size_t EPOCH = 8;
constexpr size_t MAX_PARTS = (Objects::LIMIT + META + SPAN - 1) / SPAN;
static_assert(MAX_PARTS == 48);

bool expandTokens(const uint8_t *src, size_t input, uint8_t *out, size_t size)
{
    static constexpr const char *tokens[] = {
#include "dictionary.inc"
    };
    static_assert(sizeof(tokens) / sizeof(*tokens) <= 255);
    while (input) {
        auto b = *src++;
        --input;
        if (b == 255) {
            if (!input)
                return false;
            b = *src++;
            --input;
            if (b != 255) {
                if (b >= sizeof(tokens) / sizeof(*tokens))
                    return false;
                auto len = strlen(tokens[b]);
                if (len > size)
                    return false;
                memcpy(out, tokens[b], len);
                out += len;
                size -= len;
                continue;
            }
        }
        if (!size)
            return false;
        *out++ = b;
        --size;
    }
    return size == 0;
}

void *reserveBytes(size_t n)
{
#if defined(ARDUINO_ARCH_ESP32) || defined(ESP32) || defined(ARCH_ESP32)
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(n);
#endif
}

uint16_t get16(const uint8_t *p)
{
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

uint32_t get32(const uint8_t *p)
{
    return get16(p) | (uint32_t(get16(p + 2)) << 16);
}

void digest(const uint8_t *p, size_t n, uint8_t *out)
{
    SHA256 hash;
    hash.update(p, n);
    hash.finalize(out, TAG);
}

bool matches(const uint8_t *p, size_t n, const uint8_t *tag)
{
    uint8_t actual[TAG];
    digest(p, n, actual);
    return memcmp(actual, tag, TAG) == 0;
}

bool nonzero(const uint8_t *p, size_t n)
{
    return std::any_of(p, p + n, [](uint8_t b) { return b != 0; });
}

#if M9_MW32
DreAccess access(DreStore *store)
{
    return {store,
            [](void *ctx, const uint8_t *tag, uint8_t *out, size_t capacity) {
                return static_cast<DreStore *>(ctx)->get(tag, out, capacity);
            },
            [](void *ctx, const uint8_t *tag, const uint8_t *data, size_t size) {
                return static_cast<DreStore *>(ctx)->put(tag, data, size);
            }};
}
#endif

struct Entry {
    uint8_t *data = nullptr;
    uint32_t task = 0, parent = 0;
    uint16_t size = 0;
    uint8_t resource = 0, op = 0;
    uint8_t prompt[TAG]{}, tag[TAG]{};
    bool current = false;
    uint64_t used = 0, revision = 0;
    void release()
    {
        if (data) {
            clean(data, size);
            free(data);
        }
        *this = {};
    }
};
} // namespace

// Park only the in-flight stream. The inflater, result buffer and cache stay shared.
struct Objects::Partial {
    uint64_t mask;
    uint16_t length;
    uint8_t method, count, received;
    bool full;
    uint8_t stream[LIMIT + META];
};

struct Objects::Workspace {
    lgfx_tinfl_decompressor inflater;
    uint8_t stream[LIMIT + META], result[LIMIT];
    Entry entries[SLOTS];
    Entry *base = nullptr;
    size_t bytes = 0;
    uint64_t clock = 0;
    Frame query{};
    uint8_t prompt[TAG]{};

    Entry *find(uint8_t op, uint32_t id, const uint8_t *tag = nullptr)
    {
        Entry *match = nullptr;
        for (auto &e : entries) {
            if (!e.data)
                continue;
            const bool same = (op == Create || op == Reply) ? (e.op == op && e.parent == id && !memcmp(e.prompt, prompt, TAG))
                                                            : (e.resource == op && e.task == id);
            if (same && (!tag || !memcmp(e.tag, tag, TAG)) && (!match || match->revision < e.revision))
                match = &e;
        }
        if (match)
            match->used = ++clock;
        return match;
    }

    void discard(Entry &e)
    {
        bytes -= e.size;
        e.release();
    }

    void store(uint32_t task, size_t size)
    {
        auto op = query.bytes[3];
        auto resource = op == Create || op == Reply ? uint8_t(Report) : op;
        base = nullptr;
        Entry *slot = nullptr;
        for (auto &e : entries) {
            if (e.resource == resource && e.task == task && !memcmp(e.tag, stream + 7, TAG)) {
                slot = &e;
                break;
            }
        }
        if (!slot) {
            uint8_t *copy = nullptr;
            for (;;) {
                Entry *oldest = nullptr;
                for (auto &e : entries) {
                    if (!e.data)
                        slot = &e;
                    else if (!oldest || e.used < oldest->used)
                        oldest = &e;
                }
                if (slot && bytes + size <= BUDGET) {
                    copy = static_cast<uint8_t *>(reserveBytes(size));
                    if (copy)
                        break;
                }
                if (!oldest)
                    return;
                discard(*oldest);
                slot = oldest;
            }
            memcpy(copy, result, size);
            slot->data = copy;
            slot->size = size;
            bytes += size;
            memcpy(slot->tag, stream + 7, TAG);
        }
        for (auto &e : entries)
            if (e.resource == resource && e.task == task)
                e.current = false;
        slot->current = true;
        slot->task = task;
        slot->resource = resource;
        slot->revision = slot->used = ++clock;
        if (op == Create || op == Reply) {
            slot->op = op;
            slot->parent = get32(query.bytes + 12);
            memcpy(slot->prompt, prompt, TAG);
        }
    }
};

Objects::~Objects()
{
    clear();
}

size_t Objects::cacheBytes() const
{
    return work ? work->bytes : 0;
}

void Objects::clear()
{
    if (work) {
        for (auto &e : work->entries)
            e.release();
        work->~Workspace();
        clean(work, sizeof(Workspace));
        free(work);
        work = nullptr;
    }
#if M9_MW32
    delete dre;
    dre = nullptr;
    dreOwn = dreGateway = 0;
    clean(dreKey, sizeof(dreKey));
    dreTried = false;
#endif
    restart(false);
}

bool Objects::openDre(uint32_t own, uint32_t gateway, const uint8_t *key32)
{
#if M9_MW32
    if (!DRE || !key32)
        return false;
    if (dreTried && own == dreOwn && gateway == dreGateway && !memcmp(key32, dreKey, sizeof(dreKey)))
        return dreAvailable();
    if (dreTried)
        clear();
    dreOwn = own;
    dreGateway = gateway;
    memcpy(dreKey, key32, sizeof(dreKey));
    dreTried = true;
    dre = new (std::nothrow) DreStore;
    return dre && dre->open(own, gateway, key32) && dreAvailable();
#else
    (void)own;
    (void)gateway;
    (void)key32;
    return false;
#endif
}

bool Objects::dreAvailable() const
{
#if M9_MW32
    const uint8_t *epoch = dre ? dre->epoch() : nullptr;
    return DRE && epoch && nonzero(epoch, EPOCH);
#else
    return false;
#endif
}

bool Objects::retryDre(uint32_t own, uint32_t gateway, const uint8_t *key32)
{
#if M9_MW32
    if (dreTried && !dreAvailable() && key32 && own == dreOwn && gateway == dreGateway &&
        !memcmp(key32, dreKey, sizeof(dreKey))) {
        delete dre;
        dre = nullptr;
        dreTried = false;
    }
#endif
    return openDre(own, gateway, key32);
}

bool Objects::dreRecovery() const
{
    return DRE && work && (work->query.bytes[16] & DRE_HINT) && (method == BLOCK_DRE || full);
}

void Objects::restart(bool literal)
{
    full = literal;
    verified = false;
    mask = length = method = count = received = 0;
}

bool Objects::activeRequest(const Frame &packet) const
{
    return work && !verified && (!count || received < count) && packet.size == work->query.size &&
           !memcmp(packet.bytes, work->query.bytes, packet.size);
}

bool Objects::save(Saved &saved) const
{
    if (!work || !received || received == count || saved)
        return true;
    auto *mem = reserveBytes(sizeof(Partial));
    if (!mem)
        return false;
    auto *part = new (mem) Partial{mask, length, method, count, received, full, {}};
    memcpy(part->stream, work->stream, sizeof(part->stream));
    saved = Saved(part, [](Partial *p) {
        clean(p, sizeof(Partial));
        free(p);
    });
    return true;
}

void Objects::restore(Saved &saved)
{
    if (!saved)
        return;
    mask = saved->mask;
    length = saved->length;
    method = saved->method;
    count = saved->count;
    received = saved->received;
    full = saved->full;
    memcpy(work->stream, saved->stream, sizeof(saved->stream));
    saved.reset();
}

bool Objects::begin(const Frame &plain, Frame &packet, const Frame *retry)
{
    if (plain.size < HEADER || plain.size > HEADER + BLOCK || !validPrefix(plain.bytes, plain.size) || plain.bytes[16])
        return false;
    const auto op = plain.bytes[3];
    const auto id = get32(plain.bytes + 12);
    if (!id || !isObject(op))
        return false;
    if (op == Create || op == Reply) {
        const auto *text = plain.bytes + HEADER;
        const auto n = plain.size - HEADER;
        if (!validText(text, n) || std::all_of(text, text + n, [](uint8_t b) { return b == ' ' || b == '\n'; }))
            return false;
    }
    if (op == Turn) {
        if (plain.size != HEADER + 12 || plain.bytes[17] || !get32(plain.bytes + HEADER) ||
            std::all_of(plain.bytes + HEADER + 4, plain.bytes + HEADER + 12, [](uint8_t b) { return !b; }))
            return false;
    } else if (op != Create && op != Reply && plain.size != HEADER)
        return false;
    if (!work) {
        void *mem = reserveBytes(sizeof(Workspace));
        if (!mem)
            return false;
        work = new (mem) Workspace{};
    }
    restart(false);
    const uint8_t *epoch = nullptr;
#if M9_MW32
    if (dreAvailable())
        epoch = dre->epoch();
#endif
    if (op == Turn) {
        work->base = nullptr;
        if (retry) {
            const auto flags = retry->bytes[16];
            const bool hint = flags == DRE_HINT;
            if (!validPrefix(retry->bytes, retry->size) || (flags && (!DRE || !hint)) ||
                retry->size != plain.size + (hint ? EPOCH : 0) || memcmp(retry->bytes, plain.bytes, 16) ||
                memcmp(retry->bytes + 17, plain.bytes + 17, plain.size - 17) ||
                (hint && !nonzero(retry->bytes + plain.size, EPOCH)))
                return false;
            packet = *retry;
        } else {
            packet = plain;
            if (epoch) {
                packet.bytes[16] = DRE_HINT;
                memcpy(packet.bytes + packet.size, epoch, EPOCH);
                packet.size += EPOCH;
            }
        }
        packet.packetId = plain.packetId;
        work->query = packet;
        return true;
    }
    const size_t n = plain.size - HEADER;
    digest(plain.bytes + HEADER, n, work->prompt);
    const auto findBase = [&](const uint8_t *tag) {
        auto *entry = work->find(op, id, tag);
        if (!entry && op == Reply)
            entry = work->find(Report, id, tag);
        return entry && matches(entry->data, entry->size, entry->tag) ? entry : nullptr;
    };
    Entry *base = nullptr;
    if (retry) {
        const uint8_t flags = retry->bytes[16], baseSize = flags & ~DRE_HINT;
        const bool hint = flags & DRE_HINT;
        if (retry->size < HEADER || !validPrefix(retry->bytes, retry->size) || memcmp(plain.bytes + 3, retry->bytes + 3, 13) ||
            (hint && !DRE) || (baseSize != 0 && baseSize != TAG) || retry->size != HEADER + n + baseSize + (hint ? EPOCH : 0) ||
            retry->bytes[17] != n || memcmp(plain.bytes + HEADER, retry->bytes + HEADER + baseSize, n) ||
            (hint && !nonzero(retry->bytes + retry->size - EPOCH, EPOCH)))
            return false;
        packet = *retry;
        // A different revision may have become current while this command was queued.
        if (baseSize)
            base = findBase(packet.bytes + HEADER);
    } else {
        if (HEADER + TAG + n + (epoch ? EPOCH : 0) <= MAX_PACKET)
            base = findBase(nullptr);
        packet = plain;
        packet.bytes[2] = VERSION;
        packet.bytes[16] = (base ? TAG : 0) | (epoch ? DRE_HINT : 0);
        packet.bytes[17] = n;
        if (base) {
            memcpy(packet.bytes + HEADER, base->tag, TAG);
            memcpy(packet.bytes + HEADER + TAG, plain.bytes + HEADER, n);
            packet.size += TAG;
        }
        if (epoch) {
            memcpy(packet.bytes + packet.size, epoch, EPOCH);
            packet.size += EPOCH;
        }
    }
    packet.packetId = plain.packetId;
    work->query = packet;
    work->base = base;
    return true;
}

Progress Objects::append(const uint8_t *p, size_t n)
{
    if (!work || !p || n <= OFFSET || n > MAX_PACKET || memcmp(p, "MW\3", 3) || memcmp(p + 4, work->query.bytes + 4, 8) ||
        p[3] < LITERAL ||
        p[3] > (full                                        ? DEFLATE
                : DRE && (work->query.bytes[16] & DRE_HINT) ? BLOCK_DRE
                : EXTENDED                                  ? DICTIONARY
                                                            : PATCH))
        return Progress::Ignore;
    const uint8_t seq = p[12], total = p[13];
    const size_t off = size_t(seq) * SPAN, bytes = n - OFFSET;
    if (seq >= total || total > MAX_PARTS || (seq + 1 < total && bytes != SPAN) || off + bytes > sizeof(work->stream))
        return Progress::Ignore;
    if (count && (method != p[3] || total != count))
        return Progress::Invalid;
    auto *dest = work->stream + off;
    const uint64_t bit = uint64_t(1) << seq;
    if (mask & bit)
        return ((seq + 1 == total && length != off + bytes) || memcmp(dest, p + OFFSET, bytes)) ? Progress::Invalid
                                                                                                : Progress::Ignore;
    method = p[3];
    count = total;
    memcpy(dest, p + OFFSET, bytes);
    if (seq + 1 == count)
        length = off + bytes;
    mask |= bit;
    if (++received != count)
        return Progress::Advanced;
    verified = decode();
    return verified ? Progress::Complete : Progress::Invalid;
}

bool Objects::decode()
{
    if (length < META || !task() || !state() || state() > 10 || size() > LIMIT ||
        (work->query.bytes[3] != Create && task() != get32(work->query.bytes + 12)))
        return false;
    const size_t n = size();
    size_t input = length - META;
    auto *src = work->stream + META;
    auto *dst = work->result;
    if (method == LITERAL) {
        if (input != n)
            return false;
        memcpy(dst, src, n);
    } else if (method == DEFLATE) {
        if (!n || !input)
            return false;
        auto &d = work->inflater;
        lgfx_tinfl_init(&d);
        size_t output = n;
        if (lgfx_tinfl_decompress(&d, src, &input, dst, dst, &output, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) !=
                TINFL_STATUS_DONE ||
            output != n || input != length - META || d.m_num_bits >= 8)
            return false;
    } else if (method == DICTIONARY) {
        if (!expandTokens(src, input, dst, n))
            return false;
#if M9_MW32
    } else if (method == BLOCK_DRE) {
        if (!DRE || !(work->query.bytes[16] & DRE_HINT) || !dreAvailable() ||
            memcmp(dre->epoch(), work->query.bytes + work->query.size - EPOCH, EPOCH) ||
            !decodeDre(src, input, dst, n, access(dre)) || !dreAvailable() ||
            memcmp(dre->epoch(), work->query.bytes + work->query.size - EPOCH, EPOCH))
            return false;
#endif
    } else {
        auto *base = work->base;
        if (!base || !matches(base->data, base->size, work->query.bytes + HEADER))
            return false;
        if (method == SAME) {
            if (input || base->size != n)
                return false;
            memcpy(dst, base->data, n);
        } else if (method == SLIDE) {
            if (input < 4 || work->query.bytes[3] != History)
                return false;
            const size_t keep = get16(src), drop = get16(src + 2);
            if (keep + drop > base->size || base->size - drop + input - 4 != n)
                return false;
            memcpy(dst, base->data, keep);
            memcpy(dst + keep, base->data + keep + drop, base->size - keep - drop);
            memcpy(dst + base->size - drop, src + 4, input - 4);
        } else {
            if (input < 4)
                return false;
            const size_t left = get16(src), right = get16(src + 2);
            if (left + right > base->size || left + right + input - 4 != n)
                return false;
            memcpy(dst, base->data, left);
            memcpy(dst + left, src + 4, input - 4);
            memcpy(dst + n - right, base->data + base->size - right, right);
        }
    }
    return matches(dst, n, work->stream + 7) && validText(dst, n);
}

bool Objects::repair(Frame &packet, bool selective)
{
    if (!work)
        return false;
    packet = work->query;
    if (selective && received && received < count) {
        unsigned i = 0;
        while (mask & (uint64_t(1) << i))
            ++i;
        const unsigned start = i & ~7U;
        const auto missing = (((uint64_t(1) << count) - 1) & ~mask);
        if (EXTENDED && (missing >> (start + 8))) {
            packet.bytes[3] = 32;
            for (unsigned j = 0; j < 6; ++j)
                packet.bytes[PREFIX + j] = missing >> (8 * j);
            packet.size = PREFIX + 6;
            return true;
        }
        packet.bytes[3] = 31;
        packet.bytes[12] = start;
        packet.bytes[13] = missing >> start;
        packet.size = 14;
        return true;
    }
    if (full)
        return false;
    restart(true);
    packet.bytes[3] = 30;
    packet.size = PREFIX;
    return true;
}

bool Objects::resume(Frame &packet, bool forceFull)
{
    if (!work || verified || (count && received == count))
        return false;
    if (forceFull)
        full = true;
    else if (received)
        return repair(packet, true);
    packet = work->query;
    if (full) {
        packet.bytes[3] = 30;
        packet.size = PREFIX;
    }
    return true;
}

void Objects::accept()
{
    if (!verified)
        return;
    verified = false;
#if M9_MW32
    if (dreAvailable())
        seedDre(work->result, size(), access(dre));
#endif
    const auto op = work->query.bytes[3];
    if (op == Create || op == Reply || (op != Turn && state() != 9))
        invalidate(task());
    if ((op == History || op == Report) && !size())
        for (auto &e : work->entries)
            if (e.task == task() && e.resource == op)
                e.current = false;
    if (size() && state() == 9 && op != Turn)
        work->store(task(), size());
}

void Objects::refresh(uint32_t task, const Versions &versions)
{
    if (!work)
        return;
    for (auto &e : work->entries) {
        if (e.task != task || (e.resource != History && e.resource != Report))
            continue;
        const auto &hint = e.resource == History ? versions.history : versions.report;
        e.current = hint.frames && e.size == hint.bytes && !memcmp(e.tag, hint.tag, TAG);
        if (e.current)
            e.revision = ++work->clock;
    }
}

void Objects::invalidate(uint32_t task)
{
    if (work)
        for (auto &e : work->entries)
            if (e.task == task)
                e.current = false;
}

bool Objects::cached(uint8_t op, uint32_t task, std::string &out)
{
    if (!work || (op != History && op != Report))
        return false;
    auto *e = work->find(op, task);
    if (!e || !e->current || !matches(e->data, e->size, e->tag))
        return false;
    out.assign(reinterpret_cast<const char *>(e->data), e->size);
    return true;
}

uint32_t Objects::task() const
{
    return get32(work->stream);
}
uint8_t Objects::state() const
{
    return work->stream[4];
}
size_t Objects::size() const
{
    return get16(work->stream + 5);
}
const uint8_t *Objects::data() const
{
    return work->result;
}
} // namespace flipctl::meshwork::wire
#endif
