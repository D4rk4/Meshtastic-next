#pragma once
#include "../MapSet.h"
#include <cassert>
#include <fstream>

struct FileSource final : flipctl::carto::Source {
    std::ifstream input;
    uint32_t length = 0;
    unsigned reads = 0, bytes = 0;
    FileSource() = default;
    explicit FileSource(const char *path) : input(path, std::ios::binary | std::ios::ate), length(input.tellg()) { assert(input); }
    uint32_t size() const override { return length; }
    bool read(uint32_t pos, uint8_t *dst, size_t count) override
    {
        ++reads;
        bytes += count;
        return bool(input.seekg(pos).read(reinterpret_cast<char *>(dst), count));
    }
};
