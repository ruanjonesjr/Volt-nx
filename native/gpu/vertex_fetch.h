#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

class Memory;

enum class VertexComponentFormat : uint8_t {
    Float32,
    UInt8Unorm
};

struct VertexAttributeDesc {
    uint32_t offset = 0U;
    uint8_t components = 0U;
    VertexComponentFormat format = VertexComponentFormat::Float32;
};

struct VertexStreamDesc {
    uint64_t address = 0ULL;
    uint32_t stride = 0U;
    uint32_t vertexCount = 0U;
    VertexAttributeDesc position{0U, 3U, VertexComponentFormat::Float32};
    VertexAttributeDesc color{12U, 4U, VertexComponentFormat::UInt8Unorm};
};

struct DecodedVertex {
    float position[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
};

// Reads a bounded interleaved guest vertex stream into renderer-neutral floats.
// Output is replaced only after every vertex has been validated and decoded.
bool fetchVertexStream(const Memory& memory, const VertexStreamDesc& desc,
                       std::vector<DecodedVertex>& output);
