#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

enum class SwitchExecFormat {
    Unknown,
    Nso0,
    Nro0,
    RawCode
};

struct SwitchExecInfo {
    SwitchExecFormat format = SwitchExecFormat::Unknown;
    std::string formatLabel = "Unknown";
    uint32_t flags = 0;
    uint32_t textOffset = 0;
    uint32_t textSize = 0;
    uint32_t rodataOffset = 0;
    uint32_t rodataSize = 0;
    uint32_t dataOffset = 0;
    uint32_t dataSize = 0;
    uint32_t bssSize = 0;
    bool textCompressed = false;
    bool rodataCompressed = false;
    bool dataCompressed = false;
    std::string summary;
};

SwitchExecInfo inspectSwitchExecutableBuffer(const uint8_t* buf, size_t len);
std::string describeNsoSegments(const SwitchExecInfo& info);
