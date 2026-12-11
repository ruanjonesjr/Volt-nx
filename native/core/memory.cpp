#include "memory.h"
#include <algorithm>
#include <cstring>

Memory::Memory(size_t sizeBytes) : data_(sizeBytes, 0U) {}

bool Memory::inBounds(uint64_t addr, size_t count) const {
    if (count > data_.size()) return false;
    return addr <= static_cast<uint64_t>(data_.size() - count);
}

bool Memory::isRegionAvailable(uint64_t base, size_t regionSize) const {
    if (regionSize == 0U || !inBounds(base, regionSize)) return false;
    const uint64_t end = base + static_cast<uint64_t>(regionSize);
    for (const MappedRegion& region : regions_) {
        if (region.size == 0U) continue;
        const uint64_t regionEnd = region.base + static_cast<uint64_t>(region.size);
        if (base < regionEnd && region.base < end) return false;
    }
    return true;
}

bool Memory::isMapped(uint64_t base, size_t regionSize) const {
    if (regionSize == 0U || !inBounds(base, regionSize)) return false;
    const uint64_t end = base + static_cast<uint64_t>(regionSize);
    uint64_t cursor = base;
    for (const MappedRegion& region : regions_) {
        const uint64_t regionEnd = region.base + static_cast<uint64_t>(region.size);
        if (regionEnd <= cursor || region.base > cursor) continue;
        cursor = std::min(end, regionEnd);
        if (cursor == end) return true;
    }
    return false;
}

bool Memory::isExecutable(uint64_t address, size_t instructionSize) const {
    if (instructionSize == 0U || !inBounds(address, instructionSize)) return false;
    const uint64_t end = address + static_cast<uint64_t>(instructionSize);
    for (const MappedRegion& region : regions_) {
        if (!region.executable || address < region.base) continue;
        const uint64_t regionEnd = region.base + static_cast<uint64_t>(region.size);
        if (end <= regionEnd) return true;
    }
    return false;
}

uint32_t Memory::read32(uint64_t addr) const {
    if (!inBounds(addr, 4U)) return 0U;
    return static_cast<uint32_t>(data_[static_cast<size_t>(addr)]) |
           (static_cast<uint32_t>(data_[static_cast<size_t>(addr) + 1U]) << 8) |
           (static_cast<uint32_t>(data_[static_cast<size_t>(addr) + 2U]) << 16) |
           (static_cast<uint32_t>(data_[static_cast<size_t>(addr) + 3U]) << 24);
}

void Memory::write32(uint64_t addr, uint32_t val) {
    if (!inBounds(addr, 4U)) return;
    const size_t i = static_cast<size_t>(addr);
    data_[i] = static_cast<uint8_t>(val);
    data_[i + 1U] = static_cast<uint8_t>(val >> 8);
    data_[i + 2U] = static_cast<uint8_t>(val >> 16);
    data_[i + 3U] = static_cast<uint8_t>(val >> 24);
}

size_t Memory::writeBytes(uint64_t addr, const uint8_t* src, size_t count) {
    if ((!src && count != 0U) || !inBounds(addr, count)) return 0U;
    if (count != 0U)
        std::copy_n(src, count, data_.begin() + static_cast<std::ptrdiff_t>(addr));
    return count;
}

size_t Memory::readBytes(uint64_t addr, uint8_t* dst, size_t count) const {
    if ((!dst && count != 0U) || !inBounds(addr, count)) return 0U;
    if (count != 0U)
        std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(addr), count, dst);
    return count;
}

bool Memory::mapRegion(uint64_t base, size_t regionSize, const std::string& label,
                       bool executable) {
    if (!isRegionAvailable(base, regionSize)) return false;
    regions_.push_back(MappedRegion{base, regionSize, label, executable});
    std::sort(regions_.begin(), regions_.end(),
              [](const MappedRegion& a, const MappedRegion& b) {
                  return a.base < b.base;
              });
    return true;
}

void Memory::rollback(size_t checkpointIndex) {
    if (checkpointIndex >= regions_.size()) return;
    for (size_t i = checkpointIndex; i < regions_.size(); ++i) {
        const MappedRegion& region = regions_[i];
        if (inBounds(region.base, region.size))
            std::fill_n(data_.begin() + static_cast<std::ptrdiff_t>(region.base),
                        region.size, 0U);
    }
    regions_.resize(checkpointIndex);
    std::sort(regions_.begin(), regions_.end(),
              [](const MappedRegion& a, const MappedRegion& b) {
                  return a.base < b.base;
              });
}
