#include "memory.h"
#include <algorithm>

Memory::Memory(size_t sizeBytes) : data_(sizeBytes, 0U) {}

bool Memory::inBounds(uint64_t addr, size_t size) const {
    if (size > data_.size() || addr > data_.size() - size) {
        return false;
    }
    return true;
}

bool Memory::isRegionAvailable(uint64_t base, size_t regionSize) const {
    if (regionSize == 0U || !inBounds(base, regionSize)) return false;
    for (const MappedRegion& region : regions_) {
        if (region.size == 0U) continue;
        const bool overlaps = base >= region.base
            ? (base - region.base < region.size)
            : (region.base - base < regionSize);
        if (overlaps) return false;
    }
    return true;
}

uint32_t Memory::read32(uint64_t addr) const {
    if (!inBounds(addr, 4U)) return 0U;
    return static_cast<uint32_t>(data_[addr]) |
           (static_cast<uint32_t>(data_[addr + 1U]) << 8) |
           (static_cast<uint32_t>(data_[addr + 2U]) << 16) |
           (static_cast<uint32_t>(data_[addr + 3U]) << 24);
}

void Memory::write32(uint64_t addr, uint32_t val) {
    if (!inBounds(addr, 4U)) return;
    data_[addr] = static_cast<uint8_t>(val & 0xFFU);
    data_[addr + 1U] = static_cast<uint8_t>((val >> 8) & 0xFFU);
    data_[addr + 2U] = static_cast<uint8_t>((val >> 16) & 0xFFU);
    data_[addr + 3U] = static_cast<uint8_t>((val >> 24) & 0xFFU);
}

size_t Memory::writeBytes(uint64_t addr, const uint8_t* src, size_t count) {
    if (!src || count == 0 || addr >= data_.size()) return 0;
    size_t avail = std::min(count, static_cast<size_t>(data_.size() - addr));
    std::copy_n(src, avail, data_.begin() + static_cast<std::ptrdiff_t>(addr));
    return avail;
}

size_t Memory::readBytes(uint64_t addr, uint8_t* dst, size_t count) const {
    if (!dst || count == 0 || addr >= data_.size()) return 0;
    size_t avail = std::min(count, static_cast<size_t>(data_.size() - addr));
    std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(addr), avail, dst);
    return avail;
}

void Memory::mapRegion(uint64_t base, size_t regionSize, const std::string& label, bool executable) {
    regions_.push_back(MappedRegion{base, regionSize, label, executable});
}
