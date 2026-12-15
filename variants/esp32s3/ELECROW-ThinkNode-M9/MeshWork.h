#pragma once

#include <cstddef>
#include <cstdint>

namespace flipctl
{
struct Mesh;
class Paint;

#ifdef M9_SLINT
namespace slint { struct ListFrame; }
#endif

namespace meshwork
{
// Both the controller and the keyboard dispatch run in MeshtasticView's display task.
struct Frame {
    uint32_t destination = 0;
    uint32_t packetId = 0;
    uint8_t bytes[192]{};
    size_t size = 0;
};

const Frame *take();
void delivery(uint32_t from, uint32_t packetId, bool failed);
void receive(uint32_t from, uint32_t to, bool encrypted, const uint8_t *bytes, size_t size);
void open(Mesh &mesh);
void closeDemo();
bool key(Mesh &mesh, uint32_t code);
void draw(Paint &paint);
#ifdef M9_SLINT
void draw(slint::ListFrame &frame);
#endif
const char *summary();
} // namespace meshwork
} // namespace flipctl
