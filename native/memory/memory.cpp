#include "memory.h"
#include "logger.h"

Memory::Memory(size_t size) : data_(size, 0) {}

bool Memory::inBounds(uint64_t addr, size_t len) const {
    if (len > data_.size()) return false;
    if (addr > data_.size() - len) return false;
    return true;
}

uint8_t Memory::read8(uint64_t addr) const {
    if (!inBounds(addr, 1)) return 0;
    return data_[static_cast<size_t>(addr)];
}

uint32_t Memory::read32(uint64_t addr) const {
    if (!inBounds(addr, 4)) return 0;
    size_t i = static_cast<size_t>(addr);
    return static_cast<uint32_t>(data_[i]) |
           (static_cast<uint32_t>(data_[i + 1]) << 8) |
           (static_cast<uint32_t>(data_[i + 2]) << 16) |
           (static_cast<uint32_t>(data_[i + 3]) << 24);
}

bool Memory::readBytes(uint64_t addr, uint8_t* dst, size_t len) const {
    if (!dst || !inBounds(addr, len)) return false;
    for (size_t i = 0; i < len; ++i) {
        dst[i] = data_[static_cast<size_t>(addr) + i];
    }
    return true;
}

void Memory::write8(uint64_t addr, uint8_t val) {
    if (!inBounds(addr, 1)) return;
    data_[static_cast<size_t>(addr)] = val;
}

void Memory::write32(uint64_t addr, uint32_t val) {
    if (!inBounds(addr, 4)) return;
    size_t i = static_cast<size_t>(addr);
    data_[i]     = static_cast<uint8_t>(val & 0xFFU);
    data_[i + 1] = static_cast<uint8_t>((val >> 8) & 0xFFU);
    data_[i + 2] = static_cast<uint8_t>((val >> 16) & 0xFFU);
    data_[i + 3] = static_cast<uint8_t>((val >> 24) & 0xFFU);
}

bool Memory::writeBytes(uint64_t addr, const uint8_t* src, size_t len) {
    if (!src || !inBounds(addr, len)) return false;
    for (size_t i = 0; i < len; ++i) {
        data_[static_cast<size_t>(addr) + i] = src[i];
    }
    return true;
}

std::string Memory::regionName(uint64_t addr) const {
    if (addr < 0x00100000ULL) return "CODE_BOOT";
    if (addr < 0x00200000ULL) return "HEAP_SCRATCH";
    if (addr < 0x00800000ULL) return "APP_IMAGE";
    return "STACK_ALIAS";
}
