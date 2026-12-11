#include "memory.h"
#include "logger.h"
#include <algorithm>
#include <limits>

Memory::Memory(size_t size) : data_(size, 0) {}

bool Memory::inBounds(uint64_t addr, size_t len) const {
    if (len > data_.size()) return false;
    return addr <= static_cast<uint64_t>(data_.size() - len);
}

bool Memory::isRegionAvailable(uint64_t addr, size_t len) const {
    if (len == 0 || !inBounds(addr, len)) return false;
    const uint64_t end = addr + static_cast<uint64_t>(len);
    for (const MappedRegion& region : regions_) {
        const uint64_t regionEnd = region.base + static_cast<uint64_t>(region.size);
        if (addr < regionEnd && region.base < end) return false;
    }
    return true;
}

bool Memory::mapRegion(uint64_t addr, size_t len, const std::string& name,
                       bool executable) {
    if (!isRegionAvailable(addr, len)) return false;
    regions_.push_back({addr, len, name, executable});
    std::sort(regions_.begin(), regions_.end(),
              [](const MappedRegion& a, const MappedRegion& b) {
                  return a.base < b.base;
              });
    return true;
}

uint8_t Memory::read8(uint64_t addr) const {
    if (!inBounds(addr, 1)) return 0;
    return data_[static_cast<size_t>(addr)];
}

uint32_t Memory::read32(uint64_t addr) const {
    if (!inBounds(addr, 4)) return 0;
    const size_t i = static_cast<size_t>(addr);
    return static_cast<uint32_t>(data_[i]) |
           (static_cast<uint32_t>(data_[i + 1]) << 8) |
           (static_cast<uint32_t>(data_[i + 2]) << 16) |
           (static_cast<uint32_t>(data_[i + 3]) << 24);
}

size_t Memory::readBytes(uint64_t addr, uint8_t* dst, size_t len) const {
    if ((!dst && len != 0) || !inBounds(addr, len)) return 0;
    if (len != 0) std::copy_n(data_.data() + static_cast<size_t>(addr), len, dst);
    return len;
}

void Memory::write8(uint64_t addr, uint8_t val) {
    if (!inBounds(addr, 1)) return;
    data_[static_cast<size_t>(addr)] = val;
}

void Memory::write32(uint64_t addr, uint32_t val) {
    if (!inBounds(addr, 4)) return;
    const size_t i = static_cast<size_t>(addr);
    data_[i] = static_cast<uint8_t>(val);
    data_[i + 1] = static_cast<uint8_t>(val >> 8);
    data_[i + 2] = static_cast<uint8_t>(val >> 16);
    data_[i + 3] = static_cast<uint8_t>(val >> 24);
}

size_t Memory::writeBytes(uint64_t addr, const uint8_t* src, size_t len) {
    if ((!src && len != 0) || !inBounds(addr, len)) return 0;
    if (len != 0) std::copy_n(src, len, data_.data() + static_cast<size_t>(addr));
    return len;
}

std::string Memory::regionName(uint64_t addr) const {
    for (const MappedRegion& region : regions_) {
        if (addr >= region.base && addr - region.base < region.size)
            return region.name;
    }
    return addr < data_.size() ? "UNMAPPED" : "OUT_OF_RANGE";
}
