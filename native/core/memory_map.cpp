#include "memory_map.h"
#include "logger.h"
#include <algorithm>
#include <sstream>

EmulatorLayout setupDefaultLayout(Memory& mem, size_t ramMb) {
    size_t safeMb = (ramMb >= 64U && ramMb <= 1024U) ? ramMb : 64U;
    mem = Memory(safeMb * 1024ULL * 1024ULL);

    EmulatorLayout layout;
    size_t cap = mem.capacity();
    if (cap > 0x160000U) {
        layout.heapSize = std::min<size_t>(0x400000U, cap - layout.heapBase);
    } else {
        layout.heapSize = (cap > layout.heapBase) ? (cap - layout.heapBase) : 0U;
    }

    mem.mapRegion(layout.codeBase, 0x30000U, "CODE_SEG", true);
    mem.mapRegion(layout.stackBase, 0x20000U, "STACK_SEG", false);
    if (layout.heapSize > 0U) {
        mem.mapRegion(layout.heapBase, layout.heapSize, "HEAP_SEG", true);
    }

    std::ostringstream oss;
    oss << "Layout RAM=" << safeMb << "MB heap=0x" << std::hex << layout.heapSize;
    logInfo("MEMMAP", oss.str());
    return layout;
}
