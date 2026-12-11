#include "gpu_cmd_parser.h"
#include "gpu_state.h"
#include "memory.h"
#include <limits>
#include <vector>

namespace {
uint32_t readWordLe(const std::vector<uint8_t>& buf, size_t offset) {
    if (offset + 4 > buf.size()) return 0U;
    return static_cast<uint32_t>(buf[offset]) |
           (static_cast<uint32_t>(buf[offset + 1]) << 8) |
           (static_cast<uint32_t>(buf[offset + 2]) << 16) |
           (static_cast<uint32_t>(buf[offset + 3]) << 24);
}
} // namespace

bool processGpuPushbuffer(const Memory& mem, uint64_t addr, uint64_t sizeBytes, GpuState& gpu) {
    if (sizeBytes == 0ULL || (sizeBytes % 4ULL) != 0ULL) {
        return false;
    }
    const size_t count = static_cast<size_t>(sizeBytes);
    std::vector<uint8_t> data(count);
    if (mem.readBytes(addr, data.data(), count) != count) {
        return false;
    }

    size_t i = 0;
    while (i + 4 <= data.size()) {
        uint32_t cmd = readWordLe(data, i);
        i += 4;

        switch (cmd) {
            case 0x00010000U: { // SET_VIEWPORT
                if (i + 8 > data.size()) return false;
                int w = static_cast<int>(readWordLe(data, i));
                int h = static_cast<int>(readWordLe(data, i + 4));
                i += 8;
                gpu.setViewport(w, h);
                break;
            }
            case 0x00020000U: { // CLEAR
                if (i + 4 > data.size()) return false;
                uint32_t color = readWordLe(data, i);
                i += 4;
                gpu.enqueueClear(color);
                break;
            }
            case 0x00030000U: { // DRAW
                if (i + 8 > data.size()) return false;
                int vtx = static_cast<int>(readWordLe(data, i));
                int inst = static_cast<int>(readWordLe(data, i + 4));
                i += 8;
                gpu.enqueueDraw(vtx, inst);
                break;
            }
            case 0x00040000U: { // END_FRAME
                gpu.endFrame();
                break;
            }
            case 0x00050000U: { // BIND_SHADER
                if (i + 4 > data.size()) return false;
                int sid = static_cast<int>(readWordLe(data, i));
                i += 4;
                gpu.bindShader(sid);
                break;
            }
            case 0x00060000U: { // SET_FRAMEBUFFER
                if (i + 16 > data.size()) return false;
                int w = static_cast<int>(readWordLe(data, i));
                int h = static_cast<int>(readWordLe(data, i + 4));
                uint64_t lo = readWordLe(data, i + 8);
                uint64_t hi = readWordLe(data, i + 12);
                i += 16;
                gpu.setFramebuffer(w, h, "RGBA8", (hi << 32) | lo);
                break;
            }
            case 0x00070000U: { // BIND_TEXTURE
                if (i + 20 > data.size()) return false;
                uint32_t slot = readWordLe(data, i);
                int w = static_cast<int>(readWordLe(data, i + 4));
                int h = static_cast<int>(readWordLe(data, i + 8));
                uint64_t lo = readWordLe(data, i + 12);
                uint64_t hi = readWordLe(data, i + 16);
                i += 20;
                gpu.bindTexture(slot, w, h, (hi << 32) | lo);
                break;
            }
            case 0x00080000U: { // SET_BLEND_STATE
                if (i + 12 > data.size()) return false;
                bool enabled = readWordLe(data, i) != 0U;
                uint32_t src = readWordLe(data, i + 4);
                uint32_t dst = readWordLe(data, i + 8);
                i += 12;
                gpu.setBlendState(enabled, src, dst);
                break;
            }
            case 0x00090000U: { // SET_SCISSOR
                if (i + 16 > data.size()) return false;
                int x = static_cast<int>(readWordLe(data, i));
                int y = static_cast<int>(readWordLe(data, i + 4));
                int w = static_cast<int>(readWordLe(data, i + 8));
                int h = static_cast<int>(readWordLe(data, i + 12));
                i += 16;
                gpu.setScissor(x, y, w, h);
                break;
            }
            default:
                return false;
        }
    }
    return true;
}
