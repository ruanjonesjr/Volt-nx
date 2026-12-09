#include "container_info.h"
#include <algorithm>
#include <cstring>
#include <sstream>

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t readLe64(const uint8_t* p) {
    return static_cast<uint64_t>(readLe32(p)) |
           (static_cast<uint64_t>(readLe32(p + 4)) << 32);
}
} // namespace

SwitchContainerInfo inspectSwitchContainerBuffer(const uint8_t* buf, size_t len) {
    SwitchContainerInfo info;
    if (!buf || len < 0x10) {
        info.summary = "Buffer insuficiente para cabecalho";
        return info;
    }

    if (std::memcmp(buf, "PFS0", 4) == 0) {
        info.kind = "PFS0/NSP";
        info.valid = true;
        if (len >= 0x10) {
            info.fileCount = readLe32(buf + 0x04);
            info.stringTableSize = readLe32(buf + 0x08);
        }

        size_t tableStart = 0x10;
        size_t entryStride = 0x18;
        size_t maxEntries = std::min<size_t>(info.fileCount, 16U);
        size_t strTableOff = tableStart + static_cast<size_t>(info.fileCount) * entryStride;

        for (size_t i = 0; i < maxEntries; ++i) {
            size_t eOff = tableStart + i * entryStride;
            if (eOff + entryStride > len) break;
            uint64_t fOff = readLe64(buf + eOff);
            uint64_t fSz = readLe64(buf + eOff + 8);
            uint32_t nameOff = readLe32(buf + eOff + 16);

            std::string name;
            if (strTableOff + nameOff < len) {
                const char* cstr = reinterpret_cast<const char*>(buf + strTableOff + nameOff);
                size_t maxLen = len - (strTableOff + nameOff);
                name.assign(cstr, strnlen(cstr, maxLen));
            }
            if (name.empty()) {
                name = "entry_" + std::to_string(i);
            }
            info.entries.push_back({name, fOff, fSz});
        }

        std::ostringstream oss;
        oss << info.kind << " | arquivos=" << info.fileCount
            << " | strTab=" << info.stringTableSize << "B";
        if (!info.entries.empty()) {
            oss << " | primeiro=" << info.entries.front().name;
        }
        info.summary = oss.str();
        return info;
    }

    if (len >= 0x104 && std::memcmp(buf + 0x100, "HEAD", 4) == 0) {
        info.kind = "XCI";
        info.valid = true;
        info.xciFlags = buf[0x10D];
        std::ostringstream oss;
        oss << "XCI/HEAD | flags=0x" << std::hex << static_cast<int>(info.xciFlags);
        info.summary = oss.str();
        return info;
    }

    std::ostringstream oss;
    oss << "Desconhecido (" << len << "B)";
    info.summary = oss.str();
    return info;
}
