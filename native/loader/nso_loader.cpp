#include "nso_loader.h"
#include "lz4_decode.h"
#include "memory.h"
#include <cstdint>
#include <vector>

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

    uint32_t textCompSize = (bytes.size() >= 0x64) ? u32Le(bytes, 0x60) : hdr.textSize;
    uint32_t roCompSize   = (bytes.size() >= 0x68) ? u32Le(bytes, 0x64) : hdr.roSize;
    uint32_t dataCompSize = (bytes.size() >= 0x6C) ? u32Le(bytes, 0x68) : hdr.dataSize;

    auto mapSegment = [&](uint32_t fileOff, uint32_t memOff, uint32_t rawSize, uint32_t compSize, bool isLz4) -> bool {
        if (rawSize == 0U) return true;
        uint32_t readLen = isLz4 ? compSize : rawSize;
        if (readLen == 0U) return false;
        const size_t fOff = static_cast<size_t>(fileOff);
          const size_t rLen = static_cast<size_t>(readLen);
          if (fOff > bytes.size() || rLen > bytes.size() - fOff) return false;
          if (static_cast<uint64_t>(memOff) > UINT64_MAX - baseAddr) return false;

        if (!isLz4) {
            return mem.writeBytes(baseAddr + memOff, bytes.data() + fileOff, rawSize) == rawSize;
        }

        std::vector<uint8_t> decompressed(rawSize, 0U);
        Lz4DecodeResult dec = decompressLz4Block(
            bytes.data() + fileOff,
            static_cast<size_t>(compSize),
            decompressed.data(),
            decompressed.size()
        );
        if (!dec.ok || dec.bytesWritten != static_cast<size_t>(rawSize)) {
            return false;
        }
        return mem.writeBytes(baseAddr + memOff, decompressed.data(), decompressed.size()) == decompressed.size();
    };

    bool textLz4 = (hdr.flags & (1U << 0)) != 0U;
    bool roLz4   = (hdr.flags & (1U << 1)) != 0U;
    bool dataLz4 = (hdr.flags & (1U << 2)) != 0U;

    if (!mapSegment(hdr.textOffset, hdr.textMemOffset, hdr.textSize, textCompSize, textLz4)) return false;
    if (!mapSegment(hdr.roOffset, hdr.roMemOffset, hdr.roSize, roCompSize, roLz4)) return false;
    if (!mapSegment(hdr.dataOffset, hdr.dataMemOffset, hdr.dataSize, dataCompSize, dataLz4)) return false;

    if (outInfo) *outInfo = hdr;
    return true;
}
