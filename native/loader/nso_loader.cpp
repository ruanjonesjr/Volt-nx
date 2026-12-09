#include "nso_loader.h"
#include "memory.h"

namespace {
uint32_t u32Le(const std::vector<uint8_t>& b, size_t off) {
    if (off + 4 > b.size()) return 0U;
    return static_cast<uint32_t>(b[off]) |
           (static_cast<uint32_t>(b[off + 1]) << 8) |
           (static_cast<uint32_t>(b[off + 2]) << 16) |
           (static_cast<uint32_t>(b[off + 3]) << 24);
}
} // namespace

bool NsoLoader::parseHeader(const std::vector<uint8_t>& bytes, NsoHeaderInfo& out) {
    // Magic "NSO0" = 0x304F534E em little-endian
    if (bytes.size() < 0x40) return false;
    uint32_t magic = u32Le(bytes, 0x00);
    if (magic != 0x304F534EU) return false;

    out.magic = magic;
    out.flags = u32Le(bytes, 0x0C);
    out.textOffset = u32Le(bytes, 0x10);
    out.textMemOffset = u32Le(bytes, 0x14);
    out.textSize = u32Le(bytes, 0x18);
    out.roOffset = u32Le(bytes, 0x20);
    out.roMemOffset = u32Le(bytes, 0x24);
    out.roSize = u32Le(bytes, 0x28);
    out.dataOffset = u32Le(bytes, 0x30);
    out.dataMemOffset = u32Le(bytes, 0x34);
    out.dataSize = u32Le(bytes, 0x38);
    return true;
}

bool NsoLoader::mapIntoMemory(const std::vector<uint8_t>& bytes, uint64_t baseAddr, Memory& mem, NsoHeaderInfo* outInfo) {
    NsoHeaderInfo hdr;
    if (!parseHeader(bytes, hdr)) return false;

    auto copySegment = [&](uint32_t fileOff, uint32_t memOff, uint32_t size) -> bool {
        if (size == 0U) return true;
        if (static_cast<size_t>(fileOff) + static_cast<size_t>(size) > bytes.size()) return false;
        std::vector<uint8_t> slice(bytes.begin() + fileOff, bytes.begin() + fileOff + size);
        return mem.writeBytes(baseAddr + memOff, slice.data(), slice.size()) == slice.size();
    };

    if (!copySegment(hdr.textOffset, hdr.textMemOffset, hdr.textSize)) return false;
    if (!copySegment(hdr.roOffset, hdr.roMemOffset, hdr.roSize)) return false;
    if (!copySegment(hdr.dataOffset, hdr.dataMemOffset, hdr.dataSize)) return false;

    if (outInfo) *outInfo = hdr;
    return true;
}
