#pragma once
#include "memory.h"
#include <cstdint>
#include <string>

struct EmulatorLayout {
    uint64_t codeBase = 0x10000ULL;
    uint64_t stackBase = 0x40000ULL;
    uint64_t stackTop = 0x5FFF0ULL;
    uint64_t heapBase = 0x60000ULL;
    size_t heapSize = 0x100000ULL;
};

EmulatorLayout setupDefaultLayout(Memory& mem, size_t ramMb);
