#include "nso_loader.h"
#include "lz4_decode.h"
#include "memory.h"
#include <cstdint>
#include <algorithm>
#include <vector>
#include <limits>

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
    // NSO segment descriptors and compressed-size fields extend through 0x6B.
    // Reject truncated headers instead of silently substituting guessed sizes.
    if (bytes.size() < 0x6C) return false;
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

    struct Segment {
        uint32_t fileOff;
        uint32_t memOff;
        uint32_t rawSize;
        uint32_t compSize;
        bool compressed;
        const char* label;
        bool executable;
        std::vector<uint8_t> image;
    };
    const Segment descriptors[] = {
        {hdr.textOffset, hdr.textMemOffset, hdr.textSize, u32Le(bytes, 0x60),
         (hdr.flags & 1U) != 0U, "nso_text", true, {}},
        {hdr.roOffset, hdr.roMemOffset, hdr.roSize, u32Le(bytes, 0x64),
         (hdr.flags & 2U) != 0U, "nso_ro", false, {}},
        {hdr.dataOffset, hdr.dataMemOffset, hdr.dataSize, u32Le(bytes, 0x68),
         (hdr.flags & 4U) != 0U, "nso_data", false, {}}
    };
    std::vector<Segment> staged;
    staged.reserve(3);

    // Decode and validate every segment before changing guest memory.
    for (const auto& desc : descriptors) {
        if (desc.rawSize == 0U) continue;
        const uint64_t readLen = desc.compressed ? desc.compSize : desc.rawSize;
        if (readLen == 0U || desc.fileOff > bytes.size() ||
            readLen > bytes.size() - desc.fileOff ||
            desc.memOff > UINT64_MAX - baseAddr ||
            !mem.inBounds(baseAddr + desc.memOff, desc.rawSize)) {
            return false;
        }

        Segment segment = desc;
        segment.image.resize(desc.rawSize);
        if (desc.compressed) {
            Lz4DecodeResult dec = decompressLz4Block(
                bytes.data() + desc.fileOff,
                static_cast<size_t>(desc.compSize),
                segment.image.data(),
                segment.image.size());
            if (!dec.ok || dec.bytesWritten != segment.image.size()) return false;
        } else {
            std::copy_n(bytes.data() + desc.fileOff, desc.rawSize, segment.image.data());
        }

        const uint64_t begin = desc.memOff;
        const uint64_t finish = begin + desc.rawSize;
        if (!mem.isRegionAvailable(baseAddr + desc.memOff, desc.rawSize)) return false;
        for (const auto& prior : staged) {
            const uint64_t priorBegin = prior.memOff;
            const uint64_t priorFinish = priorBegin + prior.rawSize;
            if (begin < priorFinish && priorBegin < finish) return false;
        }
        staged.push_back(std::move(segment));
    }

    for (const auto& segment : staged) {
        if (mem.writeBytes(baseAddr + segment.memOff, segment.image.data(),
                           segment.image.size()) != segment.image.size()) {
            return false;
        }
    }
    for (const auto& segment : staged) {
        mem.mapRegion(baseAddr + segment.memOff, segment.rawSize,
                      segment.label, segment.executable);
    }
    if (outInfo) *outInfo = hdr;
    return true;
}
