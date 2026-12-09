#include "executable_info.h"
#include <cstring>
#include <sstream>

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
} // namespace

SwitchExecInfo inspectSwitchExecutableBuffer(const uint8_t* buf, size_t len) {
    SwitchExecInfo info;
    if (!buf || len < 16) {
        info.summary = "Buffer insuficiente";
        return info;
    }

    if (std::memcmp(buf, "NSO0", 4) == 0 && len >= 0x48) {
        info.format = SwitchExecFormat::Nso0;
        info.formatLabel = "NSO0";
        info.flags = readLe32(buf + 0x0C);
        info.textOffset = readLe32(buf + 0x10);
        info.textSize = readLe32(buf + 0x20);
        info.rodataOffset = readLe32(buf + 0x14);
        info.rodataSize = readLe32(buf + 0x24);
        info.dataOffset = readLe32(buf + 0x18);
        info.dataSize = readLe32(buf + 0x28);
        info.bssSize = readLe32(buf + 0x3C);

        info.textCompressed = (info.flags & (1U << 0)) != 0;
        info.rodataCompressed = (info.flags & (1U << 1)) != 0;
        info.dataCompressed = (info.flags & (1U << 2)) != 0;

        std::ostringstream oss;
        oss << "NSO0 | text=" << info.textSize << "B" << (info.textCompressed ? "(LZ4)" : "(raw)")
            << " | rodata=" << info.rodataSize << "B" << (info.rodataCompressed ? "(LZ4)" : "(raw)")
            << " | data=" << info.dataSize << "B" << (info.dataCompressed ? "(LZ4)" : "(raw)")
            << " | bss=" << info.bssSize << "B";
        info.summary = oss.str();
        return info;
    }

    if (len >= 0x2C && std::memcmp(buf + 0x10, "NRO0", 4) == 0) {
        info.format = SwitchExecFormat::Nro0;
        info.formatLabel = "NRO0";
        info.textOffset = readLe32(buf + 0x20);
        info.textSize = readLe32(buf + 0x24);
        info.rodataOffset = readLe32(buf + 0x28);
        info.rodataSize = readLe32(buf + 0x2C);
        info.dataOffset = readLe32(buf + 0x30);
        info.dataSize = readLe32(buf + 0x34);
        info.bssSize = readLe32(buf + 0x38);

        std::ostringstream oss;
        oss << "NRO0 | text=" << info.textSize << "B"
            << " | rodata=" << info.rodataSize << "B"
            << " | data=" << info.dataSize << "B"
            << " | bss=" << info.bssSize << "B";
        info.summary = oss.str();
        return info;
    }

    info.format = SwitchExecFormat::RawCode;
    info.formatLabel = "RAW";
    std::ostringstream oss;
    oss << "RAW (" << len << "B)";
    info.summary = oss.str();
    return info;
}

std::string describeNsoSegments(const SwitchExecInfo& info) {
    if (info.format != SwitchExecFormat::Nso0) {
        return "Nao e NSO0";
    }
    std::ostringstream oss;
    oss << ".text[@" << std::hex << info.textOffset << std::dec << "," << info.textSize << "B," << (info.textCompressed ? "LZ4" : "RAW") << "] "
        << ".rodata[@" << std::hex << info.rodataOffset << std::dec << "," << info.rodataSize << "B," << (info.rodataCompressed ? "LZ4" : "RAW") << "] "
        << ".data[@" << std::hex << info.dataOffset << std::dec << "," << info.dataSize << "B," << (info.dataCompressed ? "LZ4" : "RAW") << "]";
    return oss.str();
}
