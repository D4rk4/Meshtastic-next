// Host regression for the M9 object receiver. A partial, stale or corrupt reply must
// never replace a verified result, and a repair must not reissue the user's command.
#include "MeshWorkObjects.h"
#include <SHA256.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace flipctl::meshwork;
using namespace flipctl::meshwork::wire;

static std::vector<Frame> response(const Frame &q, const std::string &text, uint8_t mode, const std::string &data)
{
    std::string body(23, '\0');
    memcpy(body.data(), q.bytes + 12, 4);
    body[4] = 9;
    body[5] = char(text.size());
    body[6] = char(text.size() >> 8);
    SHA256 hash;
    hash.update(text.data(), text.size());
    hash.finalize(body.data() + 7, 16);
    body += data;
    std::vector<Frame> packets((body.size() + 172) / 173);
    for (size_t i = 0; i < packets.size(); ++i) {
        auto &f = packets[i];
        memcpy(f.bytes, q.bytes, 12);
        f.bytes[3] = mode;
        f.bytes[12] = i;
        f.bytes[13] = packets.size();
        const size_t n = std::min<size_t>(173, body.size() - i * 173);
        memcpy(f.bytes + 14, body.data() + 173 * i, n);
        f.size = 14 + n;
    }
    return packets;
}

// Objects::begin/append and decodeControl must reject invalid input before the
// controller can expose it. The two profiles share the prefix and even the
// 0x91 reply code, so tests must pin both request context and feature gates.
static void profiles()
{
    Frame request{}, sent{};
    request.size = HEADER;
    memcpy(request.bytes, "MW\3", 3);
    request.bytes[3] = ReadPlus;
    request.bytes[12] = 7;
    assert(!encodeControl(request, sent));
    for (unsigned i = 0; i < 8; ++i)
        request.bytes[4 + i] = i + 1;
    assert(encodeControl(request, sent) == EXTENDED);
    Control decoded;
    auto reply = request;
    reply.bytes[3] = 0x91;
    reply.bytes[16] = 9;
    memcpy(reply.bytes + 55, "OK", 2);
    assert(decodeControl(request, reply.bytes, 57, decoded) == EXTENDED);
    if (EXTENDED) {
        assert(sent.size == 16 && decoded.id == 7 && decoded.size == 2 && !memcmp(decoded.data, "OK", 2));
        for (auto pos : {17, 36}) {
            reply.bytes[pos] = 1;
            assert(!decodeControl(request, reply.bytes, 57, decoded));
            reply.bytes[pos] = 0;
        }
        assert(!decodeControl(request, reply.bytes, 54, decoded));
        assert(!decodeControl(request, reply.bytes, 188, decoded));
    }
    request.bytes[3] = Spaces;
    reply.bytes[12] = 0;
    assert(decodeControl(request, reply.bytes, 14, decoded) && !decoded.size);
    request.bytes[3] = Turns;
    assert(encodeControl(request, sent) == EXTENDED);
    request.bytes[16] = reply.bytes[12] = 255;
    reply.bytes[3] = CONTROL | Turns;
    reply.bytes[13] = 1;
    assert(!decodeControl(request, reply.bytes, 14, decoded));
    request.bytes[16] = 0;
    request.bytes[3] = Turn;
    request.size = HEADER + 4;
    Objects objects;
    assert(!objects.begin(request, sent));
    request.bytes[18] = 2;
    assert(!objects.begin(request, sent));
    request.size = HEADER + 12;
    assert(!objects.begin(request, sent));
    const uint8_t token[] = {1, 2, 0, 4, 5, 6, 7, 8};
    memcpy(request.bytes + HEADER + 4, token, sizeof(token));
    assert(objects.begin(request, sent) == EXTENDED);
    if (EXTENDED)
        assert(sent.size == 30 && !memcmp(sent.bytes, request.bytes, 30) &&
               !memcmp(sent.bytes + HEADER + 4, token, sizeof(token)));
    request.size = HEADER;
    request.bytes[3] = History;
    auto append = [&](const Frame &f) { return objects.append(f.bytes, f.size); };
    for (size_t n : {0, 150, 151, 323, 324, 8192}) {
        ++request.bytes[4];
        assert(objects.begin(request, sent));
        std::string text(n, 'a');
        const auto frames = response(sent, text, 128, text);
        assert(frames.size() == (n <= 150 ? 1 : n <= 323 ? 2 : n == 324 ? 3 : 48));
        for (size_t i = frames.size(); i-- > 0;)
            assert(append(frames[i]) == (i ? Progress::Advanced : Progress::Complete));
        objects.accept();
    }
    auto frames = response(sent, std::string(8192, 'x'), 128, std::string(8192, 'x'));
    assert(objects.begin(request, sent));
    auto bad = frames.front();
    bad.bytes[13] = 49;
    assert(append(bad) == Progress::Ignore);
    for (size_t i = 1; i < 47; ++i)
        if (i != 9)
            assert(append(frames[i]) == Progress::Advanced);
    Frame repair;
    assert(objects.resume(repair));
    if (EXTENDED) {
        const uint8_t mask[] = {1, 2, 0, 0, 0, 128};
        assert(repair.bytes[3] == 32 && repair.size == 18 && !memcmp(repair.bytes + 12, mask, 6));
    } else
        assert(repair.bytes[3] == 31 && !repair.bytes[12] && repair.bytes[13] == 1);
    assert(objects.repair(repair, false) && repair.bytes[3] == 30);
    assert(objects.resume(repair) && repair.bytes[3] == 30);
    assert(append(response(sent, "x", 133, "x").front()) == Progress::Ignore);
    const auto verifiedBytes = objects.cacheBytes();
    for (const auto state : {0, 11}) {
        assert(objects.begin(request, sent));
        auto frame = response(sent, "abc", 128, "abc").front();
        frame.bytes[18] = state;
        assert(append(frame) == Progress::Invalid);
        objects.accept();
        assert(objects.cacheBytes() == verifiedBytes);
    }
    for (auto offset : {14, 19, 21}) {
        assert(objects.begin(request, sent));
        auto frame = response(sent, "abc", 128, "abc").front();
        frame.bytes[offset] ^= 1;
        if (offset == 19) {
            frame.bytes[19] = 1;
            frame.bytes[20] = 32;
        }
        assert(append(frame) == Progress::Invalid);
    }
    assert(objects.begin(request, sent));
    auto dict = response(sent, "Running", 133, std::string("\xff\x0c", 2)).front();
    assert(append(dict) == (EXTENDED ? Progress::Complete : Progress::Ignore));
    assert(objects.begin(request, sent));
    assert(append(response(sent, "x", 133, "\xff").front()) == (EXTENDED ? Progress::Invalid : Progress::Ignore));
    assert(objects.begin(request, sent));
    assert(append(response(sent, "a!", 132, std::string("\1\0\xff\x1f!", 5)).front()) ==
           (EXTENDED ? Progress::Complete : Progress::Ignore));
    request.bytes[3] = Report;
    assert(objects.begin(request, sent));
    assert(append(response(sent, "abc", 128, "abc").front()) == Progress::Complete);
    objects.accept();
    request.bytes[3] = Reply;
    for (size_t n : {153, 154, 160, 161}) {
        std::string text(n % 2, 'x');
        while (text.size() < n)
            text += "Я";
        request.size = HEADER + n;
        memcpy(request.bytes + HEADER, text.data(), n);
        assert(objects.begin(request, sent) == (n <= 160));
        if (n <= 160) {
            assert(sent.bytes[16] == (n <= 153 ? 16 : 0));
            auto retry = sent;
            retry.bytes[16] = 15;
            assert(!objects.begin(request, sent, &retry));
        }
    }
    for (auto b : {0, 9, 11, 31, 32, 127, 208}) {
        request.size = HEADER + 1;
        request.bytes[HEADER] = b;
        assert(!objects.begin(request, sent));
    }
    puts(EXTENDED ? "PASS MW3.1 controls, bounds, mask and delta methods" : "PASS MW3 compatibility and bounds");
}

// CREATE is keyed by project and prompt. A later result must not replace the base named by a parked request.
static void parkedCreateBase()
{
    Objects receiver;
    Frame request{}, sent{};
    memcpy(request.bytes, "MW\3", 3);
    request.bytes[3] = Create;
    request.bytes[4] = 1;
    request.bytes[12] = 7;
    request.bytes[HEADER] = 'Q';
    request.size = HEADER + 1;
    auto accept = [&](const char *text, uint8_t task) {
        assert(receiver.begin(request, sent));
        auto reply = response(sent, text, 128, text).front();
        reply.bytes[14] = task;
        assert(receiver.append(reply.bytes, reply.size) == Progress::Complete);
        receiver.accept();
    };
    accept("first", 41);
    ++request.bytes[4];
    Frame parked{};
    assert(receiver.begin(request, parked) && parked.bytes[16] == 16);
    ++request.bytes[4];
    accept("second", 42);
    --request.bytes[4];
    assert(receiver.begin(request, sent, &parked) && !memcmp(sent.bytes, parked.bytes, parked.size));
    auto same = response(sent, "first", 130, "").front();
    same.bytes[14] = 43;
    assert(receiver.append(same.bytes, same.size) == Progress::Complete);
    assert(receiver.task() == 43 && receiver.size() == 5 && !memcmp(receiver.data(), "first", 5));
    puts("PASS CREATE retry uses original tagged base across project revisions");
}

int main()
{
    profiles();
    parkedCreateBase();
    // A compact control must bind to the request ID, operation and page.
    Frame req{}, sent{};
    req.size = HEADER;
    memcpy(req.bytes, "MW\3", 3);
    req.bytes[4] = 1;
    req.bytes[12] = 42;
    for (uint8_t op = 1; op <= 14; ++op) {
        req.bytes[3] = op;
        req.bytes[16] = isList(op) ? 7 : 0;
        if (isObject(op)) {
            assert(!encodeControl(req, sent));
            continue;
        }
        assert(encodeControl(req, sent));
        assert(sent.size == (op == Overview ? 12U : op == Tasks ? 17U : isList(op) ? 13U : 16U));
        Frame reply = sent;
        reply.bytes[3] = 0x90 | op;
        if (op == Overview)
            reply.size = 16;
        else if (isList(op)) {
            reply.bytes[12] = 7;
            reply.bytes[13] = 1;
            reply.size = 14;
        } else {
            reply.bytes[16] = op == Approval ? 5 : 9;
            reply.bytes[17] = 'x';
            reply.size = 18;
        }
        Control out;
        assert(decodeControl(req, reply.bytes, reply.size, out));
        if (isList(op))
            assert(out.page == 7 && out.more);
        if (op == Approval)
            assert(out.id == 42 && out.state == 5);
        for (unsigned offset : {2, 3, 7}) {
            reply.bytes[offset] ^= 1;
            assert(!decodeControl(req, reply.bytes, reply.size, out));
            reply.bytes[offset] ^= 1;
        }
        if (isList(op) || op == Read || op == Stop) {
            ++reply.bytes[12];
            assert(!decodeControl(req, reply.bytes, reply.size, out));
        }
    }
    puts("PASS compact control requests and typed replies, all 14 operations classified");
    Objects receiver;
    Frame p{}, q{}, repair{};
    p.size = HEADER;
    memcpy(p.bytes, "MW\3", 3);
    p.bytes[3] = 13;
    p.bytes[4] = 1;
    p.bytes[12] = 42;
    auto feed = [&](const Frame &f) { return receiver.append(f.bytes, f.size); };
    const std::string original(8192, 'x');
    assert(receiver.begin(p, q) && q.size == 18 && q.bytes[2] == 3);
    auto packets = response(q, original, 128, original);
    assert(packets.size() == 48);
    for (size_t i = 48; i-- > 0;) {
        if (i == 6)
            continue;
        assert(feed(packets[i]) == Progress::Advanced);
        assert(feed(packets[i]) == Progress::Ignore);
    }
    assert(receiver.repair(repair, true) && repair.bytes[3] == 31 && repair.bytes[12] == 0 && repair.bytes[13] == 64);
    assert(feed(packets[6]) == Progress::Complete);
    receiver.accept();
    std::string read;
    assert(receiver.cached(13, 42, read) && read == original && !receiver.cached(7, 42, read));
    ++p.bytes[4];
    assert(receiver.begin(p, q) && q.size == 34 && q.bytes[16] == 16);
    assert(feed(packets[0]) == Progress::Ignore);
    assert(feed(response(q, original, 130, "")[0]) == Progress::Complete);
    receiver.accept();
    assert(receiver.begin(p, q));
    const std::string edited = original.substr(0, 8000) + "A" + original.substr(8100);
    assert(feed(response(q, edited, 131, std::string("\x40\x1f\x5c\x00", 4) + "A")[0]) == Progress::Complete);
    receiver.accept();
    assert(receiver.cached(13, 42, read) && read == edited);
    assert(receiver.begin(p, q));
    assert(feed(response(q, edited, 131, std::string(4, '\xff'))[0]) == Progress::Invalid);
    receiver.accept();
    assert(receiver.repair(repair, false) && repair.bytes[3] == 30 && repair.size == 12 &&
           !memcmp(repair.bytes + 4, q.bytes + 4, 8));
    assert(!receiver.repair(repair, false));
    assert(feed(response(q, edited, 130, "")[0]) == Progress::Ignore);
    assert(feed(response(q, "a", 128, "b")[0]) == Progress::Invalid);
    assert(receiver.cached(13, 42, read) && read == edited);
    const std::string compressed("\x73\x74\x1c\x05\xa3\x60\x14\x8c\x54\x00\x00", 11);
    for (bool valid : {false, true}) {
        assert(receiver.begin(p, q));
        const auto frame = response(q, std::string(1024, 'A'), 129, compressed + (valid ? "" : "!"))[0];
        assert(feed(frame) == (valid ? Progress::Complete : Progress::Invalid));
    }
    receiver.accept();
    assert(receiver.cached(13, 42, read) && read == std::string(1024, 'A'));
    receiver.invalidate(42);
    assert(!receiver.cached(13, 42, read));
    p.bytes[3] = 5;
    p.size = HEADER + 153;
    memset(p.bytes + HEADER, 'x', 153);
    assert(receiver.begin(p, q) && q.size == MAX_PACKET);
    auto retry = q;
    receiver.clear();
    assert(receiver.begin(p, q, &retry) && !memcmp(q.bytes, retry.bytes, q.size));
    assert(feed(response(q, original, 130, "")[0]) == Progress::Invalid);
    memset(p.bytes + p.size, 'x', 7);
    p.size += 7;
    assert(receiver.begin(p, q) && q.size == 178 && !q.bytes[16]);
    receiver.clear();
    p.bytes[3] = 13;
    p.size = HEADER;
    for (int id = 1; id <= 17; ++id) {
        p.bytes[12] = id;
        assert(receiver.begin(p, q));
        for (auto &f : response(q, original, 128, original))
            feed(f);
        receiver.accept();
    }
    assert(!receiver.cached(13, 1, read) && receiver.cached(13, 2, read));
    assert(receiver.begin(p, q));
    auto conflict = response(q, original, 128, original).front();
    assert(feed(conflict) == Progress::Advanced);
    conflict.bytes[21] ^= 1;
    assert(feed(conflict) == Progress::Invalid);
    receiver.clear();
    assert(!receiver.cached(13, 2, read));
    puts("PASS MW3 reassembly, repair, integrity, cache bounds and retries");
}
