#pragma once
#include <cstdint>

class Memory;
class GpuState;

// Comandos de pushbuffer (32-bit words):
// 0x00010000: SET_VIEWPORT (arg0 = width, arg1 = height)
// 0x00020000: CLEAR (arg0 = color RGBA)
// 0x00030000: DRAW (arg0 = vertexCount, arg1 = instanceCount)
// 0x00040000: END_FRAME
// 0x00050000: BIND_SHADER (arg0 = shaderId)
// 0x00060000: SET_FRAMEBUFFER (arg0 = width, arg1 = height, arg2 = addrLo, arg3 = addrHi)
// 0x00070000: BIND_TEXTURE (arg0 = slot, arg1 = width, arg2 = height, arg3 = addrLo, arg4 = addrHi)
// 0x00080000: SET_BLEND_STATE (arg0 = enabled, arg1 = srcFactor, arg2 = dstFactor)
// 0x00090000: SET_SCISSOR (arg0 = x, arg1 = y, arg2 = width, arg3 = height)
bool processGpuPushbuffer(const Memory& mem, uint64_t addr, uint64_t sizeBytes, GpuState& gpu);
