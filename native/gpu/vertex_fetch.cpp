#include "vertex_fetch.h"
#include "memory.h"
#include <cmath>
#include <cstring>
#include <limits>

namespace {
size_t componentBytes(VertexComponentFormat format) {
    return format == VertexComponentFormat::Float32 ? sizeof(float) : sizeof(uint8_t);
}

bool validAttribute(const VertexAttributeDesc& attribute, uint32_t stride) {
    if (attribute.components == 0U || attribute.components > 4U) return false;
    const size_t bytes = componentBytes(attribute.format) * attribute.components;
    return attribute.offset <= stride && bytes <= static_cast<size_t>(stride - attribute.offset);
}

bool readAttribute(const uint8_t* vertex, const VertexAttributeDesc& attribute,
                   float* values) {
    const size_t componentSize = componentBytes(attribute.format);
    for (uint8_t i = 0; i < attribute.components; ++i) {
        if (attribute.format == VertexComponentFormat::Float32) {
            float value = 0.0f;
            std::memcpy(&value, vertex + attribute.offset + i * componentSize, sizeof(value));
            if (!std::isfinite(value)) return false;
            values[i] = value;
        } else {
            values[i] = static_cast<float>(vertex[attribute.offset + i]) / 255.0f;
        }
    }
    return true;
}
}

bool fetchVertexStream(const Memory& memory, const VertexStreamDesc& desc,
                       std::vector<DecodedVertex>& output) {
    constexpr uint32_t kMaxVertices = 1'000'000U;
    if (desc.address == 0ULL || desc.stride == 0U || desc.vertexCount == 0U ||
        desc.vertexCount > kMaxVertices ||
        !validAttribute(desc.position, desc.stride) ||
        !validAttribute(desc.color, desc.stride)) return false;

    const uint64_t totalBytes = static_cast<uint64_t>(desc.stride) * desc.vertexCount;
    if (totalBytes > std::numeric_limits<size_t>::max() ||
        desc.address > std::numeric_limits<uint64_t>::max() - totalBytes ||
        !memory.inBounds(desc.address, static_cast<size_t>(totalBytes))) return false;

    std::vector<uint8_t> raw(static_cast<size_t>(totalBytes));
    if (memory.readBytes(desc.address, raw.data(), raw.size()) != raw.size()) return false;

    std::vector<DecodedVertex> decoded(desc.vertexCount);
    for (uint32_t i = 0; i < desc.vertexCount; ++i) {
        const uint8_t* vertex = raw.data() + static_cast<size_t>(i) * desc.stride;
        if (!readAttribute(vertex, desc.position, decoded[i].position) ||
            !readAttribute(vertex, desc.color, decoded[i].color)) return false;
    }
    output.swap(decoded);
    return true;
}
