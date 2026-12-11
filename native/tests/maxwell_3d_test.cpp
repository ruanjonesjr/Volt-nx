#include "maxwell_3d.h"
#include "gpu_state.h"
#include "memory.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

static void put(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8U));
    out.push_back(static_cast<uint8_t>(value >> 16U));
    out.push_back(static_cast<uint8_t>(value >> 24U));
}
static void method(std::vector<uint8_t>& out, uint16_t address, uint32_t value) {
    put(out, (1U << 29U) | (1U << 16U) | (uint32_t(address) >> 2U));
    put(out, value);
}

int main() {
    std::vector<uint8_t> commands;
    method(commands, 0x0000U, 0xB197U); // Bind Maxwell B 3D class.
    method(commands, 0x0C00U, (1280U << 16U) | 0U);
    method(commands, 0x0C04U, (720U << 16U) | 0U);
    method(commands, 0x0D80U, 0x3F800000U); // R = 1.0
    method(commands, 0x0D84U, 0x3F000000U); // G = 0.5
    method(commands, 0x0D88U, 0x00000000U); // B = 0.0
    method(commands, 0x0D8CU, 0x3F800000U); // A = 1.0
    method(commands, 0x19D0U, 0x3CU);       // Clear RGBA.
    method(commands, 0x0D78U, 3U);          // Draw three vertices.

    Memory memory(0x10000);
    assert(memory.writeBytes(0x1000, commands) == commands.size());
    GpuState gpu;
    Maxwell3DProcessor processor;
    assert(processor.submit(memory, 0x1000, commands.size(), gpu));
    std::fprintf(stderr, "MAXWELL viewport after submit: %d x %d\\n", gpu.viewportWidth(), gpu.viewportHeight());
    assert(processor.boundClass() == 0xB197U);
    assert(gpu.viewportWidth() == 1280 && gpu.viewportHeight() == 720);
    assert(gpu.lastClearColor() == 0xFF8000FFU);
    assert(gpu.drawCalls() == 1U && gpu.totalVertices() == 3U);
    assert(processor.clearCalls() == 1U && processor.drawCalls() == 1U);

    std::vector<uint8_t> unsupported;
    method(unsupported, 0x0000U, 0xB197U);
    method(unsupported, 0x1000U, 1U);
    assert(memory.writeBytes(0x2000, unsupported) == unsupported.size());
    assert(!processor.submit(memory, 0x2000, unsupported.size(), gpu));
    return 0;
}
