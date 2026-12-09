#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct Pfs0EntryInfo {
    std::string name;
    uint64_t offset = 0;
    uint64_t size = 0;
};

struct SwitchContainerInfo {
    std::string kind = "Unknown";
    bool valid = false;
    uint32_t fileCount = 0;
    uint32_t stringTableSize = 0;
    uint8_t xciFlags = 0;
    std::vector<Pfs0EntryInfo> entries;
    std::string summary;
};

SwitchContainerInfo inspectSwitchContainerBuffer(const uint8_t* buf, size_t len);
