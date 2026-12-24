#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace flipctl
{
struct Mesh;

#ifdef M9_SLINT
namespace slint
{
struct ListFrame;
}
#endif

namespace meshwork
{
using GatewayKey = std::array<uint8_t, 32>;
GatewayKey peerKey(uint32_t node);
const GatewayKey &pairedKey();
// Both the controller and the keyboard dispatch run in the firmware event loop.
struct Frame {
    uint32_t destination = 0;
    uint32_t packetId = 0;
    uint8_t bytes[192]{};
    size_t size = 0;
};

const Frame *take();
void delivery(uint32_t from, uint32_t packetId, bool failed);
void receive(uint32_t from, uint32_t to, bool encrypted, const uint8_t *key, size_t keySize, const uint8_t *bytes, size_t size);
void open(Mesh &mesh);
void closeDemo();
void leave(Mesh &mesh);
void poll(Mesh &mesh);
bool key(Mesh &mesh, uint32_t code);
#ifdef M9_SLINT
void draw(slint::ListFrame &frame);
#endif
const char *summary();
} // namespace meshwork
} // namespace flipctl
