#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
deps="$root/.pio/libdeps/thinknode_m9-slint/Nanopb"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/mesh" "$tmp/gps" "$tmp/concurrency" "$tmp/graphics/draw"
cp "$root/src/WaypointStore.cpp" "$root/src/WaypointStore.h" "$tmp/"
cp "$root/src/modules/WaypointModule.cpp" "$tmp/"
cat >"$tmp/configuration.h" <<'EOF'
#pragma once
#define M9_SLINT 1
#define MESHTASTIC_EXCLUDE_WAYPOINT 0
#define ENABLE_WAYPOINT_PERSISTENCE 1
#define HAS_SCREEN 0
#define LOG_INFO(...) ((void)0)
#define LOG_WARN(...) ((void)0)
EOF
cat >"$tmp/Observer.h" <<'EOF'
#pragma once
template <typename T> struct Observable { void notifyObservers(T) {} };
EOF
cat >"$tmp/mesh/MeshTypes.h" <<'EOF'
#pragma once
#include <cstdint>
using NodeNum = uint32_t;
EOF
cat >"$tmp/FSCommon.h" <<'EOF'
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
struct FakeFile {
    std::vector<uint8_t> bytes;
    size_t pos = 0;
    explicit operator bool() const { return !bytes.empty(); }
    size_t readBytes(char *out, size_t count) {
        count = std::min(count, bytes.size() - pos);
        memcpy(out, bytes.data() + pos, count);
        pos += count;
        return count;
    }
    void close() {}
};
struct FakeFS {
    std::vector<uint8_t> disk;
    bool failWrite = false, failClose = false;
    bool exists(const char *) const { return !disk.empty(); }
    FakeFile open(const char *, int) const { return {disk}; }
    void mkdir(const char *) {}
};
inline FakeFS fakeFS;
#define FSCom fakeFS
#define FILE_O_READ 0
EOF
cat >"$tmp/SPILock.h" <<'EOF'
#pragma once
struct FakeLock { void lock() {} void unlock() {} };
inline FakeLock lockObject, *spiLock = &lockObject;
EOF
cat >"$tmp/SafeFile.h" <<'EOF'
#pragma once
#include "FSCommon.h"
struct SafeFile {
    std::vector<uint8_t> pending;
    SafeFile(const char *, bool) {}
    size_t write(const uint8_t *bytes, size_t size) {
        if (fakeFS.failWrite) return 0;
        pending.insert(pending.end(), bytes, bytes + size);
        return size;
    }
    bool close() {
        if (fakeFS.failClose) return false;
        fakeFS.disk = pending;
        return true;
    }
};
EOF
cat >"$tmp/concurrency/LockGuard.h" <<'EOF'
#pragma once
namespace concurrency { struct LockGuard { template <class T> explicit LockGuard(T *) {} }; }
EOF
cat >"$tmp/UptimeClock.h" <<'EOF'
#pragma once
#include <cstdint>
namespace Time { inline uint32_t getMillis() { return 100; } }
EOF
cat >"$tmp/Throttle.h" <<'EOF'
#pragma once
#include <cstdint>
struct Throttle { template <class F> static void execute(uint32_t *, uint32_t, F) {} };
EOF
cat >"$tmp/gps/RTC.h" <<'EOF'
#pragma once
#include <cstdint>
enum class RTCQuality { RTCQualityDevice };
inline uint32_t fakeNow = 1800000000;
inline uint32_t getTime() { return fakeNow; }
inline uint32_t getValidTime(RTCQuality) { return fakeNow; }
EOF
cat >"$tmp/meshUtils.h" <<'EOF'
#pragma once
#include <pb.h>
#include <meshtastic/mesh.pb.h>
size_t pb_encode_to_bytes(uint8_t *, size_t, const pb_msgdesc_t *, const void *);
bool pb_decode_from_bytes(const uint8_t *, size_t, const pb_msgdesc_t *, void *);
inline bool waypointIsActive(uint32_t expire, uint32_t now) {
    return expire <= 1 ? expire == 0 : now == 0 || expire > now;
}
inline uint32_t getFrom(const meshtastic_MeshPacket *p) { return p->from ? p->from : 10; }
inline bool isFromUs(const meshtastic_MeshPacket *p) { return p->from == 0 || p->from == 10; }
EOF
cat >"$tmp/WaypointModule.h" <<'EOF'
#pragma once
#include <meshtastic/mesh.pb.h>
enum class ProcessMessage { CONTINUE, STOP };
struct WaypointModule {
    ProcessMessage handleReceived(const meshtastic_MeshPacket &);
    bool broadcastDelete(uint32_t);
};
EOF
cat >"$tmp/NodeDB.h" <<'EOF'
#pragma once
#include <cstdint>
struct NodeDB { uint32_t getNodeNum() const { return 10; } };
inline NodeDB fakeNodeDB, *nodeDB = &fakeNodeDB;
EOF
cat >"$tmp/mesh/Router.h" <<'EOF'
#pragma once
#include <meshtastic/mesh.pb.h>
struct Router { meshtastic_MeshPacket *allocForSending() { return new meshtastic_MeshPacket{}; } };
inline Router fakeRouter, *router = &fakeRouter;
struct Pool { void release(meshtastic_MeshPacket *p) { delete p; } };
inline Pool packetPool;
EOF
cat >"$tmp/MeshService.h" <<'EOF'
#pragma once
#include <meshtastic/mesh.pb.h>
#define RX_SRC_USER 0
struct MeshService { void sendToMesh(meshtastic_MeshPacket *p, int) { delete p; } };
inline MeshService fakeService, *service = &fakeService;
EOF
for header in PowerFSM.h WaypointUtils.h ExternalNotificationModule.h graphics/SharedUIDisplay.h graphics/draw/CompassRenderer.h; do
	: >"$tmp/$header"
done
for source in pb_common pb_encode pb_decode; do
	${CC:-cc} -std=c11 -DPB_VALIDATE_UTF8=1 -fsanitize=address,undefined -I"$deps" -c "$deps/$source.c" -o "$tmp/$source.o"
done
${CXX:-c++} -std=c++20 -DPB_VALIDATE_UTF8=1 -Wall -Wextra -Werror -fsanitize=address,undefined -I"$tmp" -I"$deps" -I"$root/src" -I"$root/src/mesh/generated" -x c++ "$here/waypoint-store.cpp.in" -x none "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
