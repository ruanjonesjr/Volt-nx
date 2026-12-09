#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct NsoHeaderInfo {
    uint32_t magic = 0U;
    uint32_t flags = 0U;
    uint32_t textOffset = 0U;
    uint32_t textMemOffset = 0U;
    uint32_t textSize = 0U;
    uint32_t roOffset = 0U;
    uint32_t roMemOffset = 0U;
    uint32_t roSize = 0U;
    uint32_t dataOffset = 0U;
    uint32_t dataMemOffset = 0U;
    uint32_t dataSize = 0U;
};

class Memory;

class NsoLoader {
public:
    static bool parseHeader(const std::vector<uint8_t>& bytes, NsoHeaderInfo& out);
    static bool mapIntoMemory(const std::vector<uint8_t>& bytes, uint64_t baseAddr, Memory& mem, NsoHeaderInfo* outInfo = nullptr);
};
