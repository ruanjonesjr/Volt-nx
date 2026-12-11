#include "maxwell_3d.h"
#include "gpu_state.h"
#include "memory.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {
uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8U) |
           (uint32_t(p[2]) << 16U) | (uint32_t(p[3]) << 24U);
}
uint8_t toUnorm8(float value) {
    if (!std::isfinite(value)) return 0;
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    return static_cast<uint8_t>(clamped * 255.0f + 0.5f);
}
}

bool Maxwell3DProcessor::decode(const Memory& memory, uint64_t address, uint64_t sizeBytes,
                                std::vector<MaxwellMethod>& methods) const {
    if (sizeBytes == 0 || (sizeBytes & 3ULL) != 0 ||
        sizeBytes > 4ULL * 1024ULL * 1024ULL ||
        sizeBytes > std::numeric_limits<size_t>::max()) return false;
    const size_t byteCount = static_cast<size_t>(sizeBytes);
    std::vector<uint8_t> bytes(byteCount);
    if (memory.readBytes(address, bytes.data(), byteCount) != byteCount) return false;

    size_t cursor = 0;
    while (cursor < byteCount) {
        if (byteCount - cursor < 4) return false;
        const uint32_t header = readLe32(bytes.data() + cursor);
        cursor += 4;
        const uint32_t operation = header >> 29U;
        const uint8_t subchannel = static_cast<uint8_t>((header >> 13U) & 7U);
        const uint16_t method = static_cast<uint16_t>((header & 0x1FFFU) << 2U);

        if (operation == 7U) break; // END_PB_SEGMENT
        if (operation == 4U) { // IMMD_DATA_METHOD: data is carried in the header.
            methods.push_back(MaxwellMethod{subchannel, method, (header >> 16U) & 0x1FFFU});
            continue;
        }
        if (operation != 1U && operation != 3U) {
            // A zero word is a legal universal NOP. Other control opcodes are
            // deliberately rejected until their control-flow semantics exist.
            if (header == 0U) continue;
            return false;
        }

        const uint32_t count = (header >> 16U) & 0x1FFFU;
        if (count == 0U || count > (byteCount - cursor) / 4U) return false;
        if (methods.size() > 1'000'000U - count) return false;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t argument = readLe32(bytes.data() + cursor);
            cursor += 4;
            const uint32_t methodAddress = uint32_t(method) +
                ((operation == 1U) ? i * 4U : 0U);
            if (methodAddress > 0x1FFCU) return false;
            methods.push_back(MaxwellMethod{subchannel,
                static_cast<uint16_t>(methodAddress), argument});
        }
    }
    return !methods.empty();
}

bool Maxwell3DProcessor::execute(const MaxwellMethod& call, GpuState& output) {
    if (call.subchannel != 0U) return true;
    if (call.method == 0x0000U) { // MAXWELL_B SET_OBJECT
        const uint16_t classId = static_cast<uint16_t>(call.argument & 0xFFFFU);
        if (classId != 0xB197U) return false;
        boundClass_ = classId;
        return true;
    }
    if (boundClass_ != 0xB197U) return false;

    switch (call.method) {
        case 0x0C00U: { // SET_VIEWPORT_CLIP_HORIZONTAL(0)
            const uint32_t width = call.argument >> 16U;
            std::fprintf(stderr, "H method=%x arg=%08x width=%u\\n", call.method, call.argument, width);
            if (width == 0U || width > 16384U) return false;
            viewportWidth_ = width;
            output.setViewport(static_cast<int>(viewportWidth_), static_cast<int>(viewportHeight_));
            return true;
        }
        case 0x0C04U: { // SET_VIEWPORT_CLIP_VERTICAL(0)
            const uint32_t height = call.argument >> 16U;
            std::fprintf(stderr, "V method=%x arg=%08x height=%u\\n", call.method, call.argument, height);
            if (height == 0U || height > 16384U) return false;
            viewportHeight_ = height;
            output.setViewport(static_cast<int>(viewportWidth_), static_cast<int>(viewportHeight_));
            return true;
        }
        case 0x0D74U: // SET_VERTEX_ARRAY_START
            vertexStart_ = call.argument;
            return true;
        case 0x0D80U: case 0x0D84U: case 0x0D88U: case 0x0D8CU: {
            const size_t channel = (call.method - 0x0D80U) / 4U;
            std::memcpy(&clearColor_[channel], &call.argument, sizeof(uint32_t));
            return true;
        }
        case 0x0D78U: // DRAW_VERTEX_ARRAY
            if (call.argument == 0U || call.argument > 1'000'000U) return false;
            output.enqueueDraw(static_cast<int>(call.argument), 1);
            ++drawCalls_;
            return true;
        case 0x19D0U: { // CLEAR_SURFACE
            if ((call.argument & 0x3CU) == 0U) return false;
            const uint32_t rgba = (uint32_t(toUnorm8(clearColor_[0])) << 24U) |
                                  (uint32_t(toUnorm8(clearColor_[1])) << 16U) |
                                  (uint32_t(toUnorm8(clearColor_[2])) << 8U) |
                                   uint32_t(toUnorm8(clearColor_[3]));
            output.enqueueClear(rgba);
            ++clearCalls_;
            return true;
        }
        default:
            // Unknown Maxwell methods are not acknowledged as implemented.
            return false;
    }
}

bool Maxwell3DProcessor::submit(const Memory& memory, uint64_t address, uint64_t sizeBytes,
                                GpuState& output) {
    std::vector<MaxwellMethod> methods;
    if (!decode(memory, address, sizeBytes, methods)) return false;
    for (const MaxwellMethod& method : methods) {
        if (!execute(method, output)) return false;
        ++decodedMethods_;
    }
    return true;
}
