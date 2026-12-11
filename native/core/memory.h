#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct MappedRegion {
    uint64_t base = 0ULL;
    size_t size = 0;
    std::string label;
    bool executable = false;
};

class Memory {
public:
    explicit Memory(size_t sizeBytes = 16 * 1024 * 1024);

    bool inBounds(uint64_t addr, size_t size) const;
    bool isRegionAvailable(uint64_t base, size_t regionSize) const;
    bool isMapped(uint64_t base, size_t regionSize) const;
    bool isExecutable(uint64_t address, size_t instructionSize = 4) const;
    uint32_t read32(uint64_t addr) const;
    void write32(uint64_t addr, uint32_t val);

    size_t writeBytes(uint64_t addr, const uint8_t* src, size_t count);
    size_t writeBytes(uint64_t addr, const std::vector<uint8_t>& src) {
        return writeBytes(addr, src.data(), src.size());
    }
    size_t readBytes(uint64_t addr, uint8_t* dst, size_t count) const;

    size_t size() const { return data_.size(); }
    size_t capacity() const { return data_.size(); }

    bool mapRegion(uint64_t base, size_t regionSize, const std::string& label = "", bool executable = false);
    size_t checkpoint() const { return regions_.size(); }
    void rollback(size_t checkpoint);
    const std::vector<MappedRegion>& regions() const { return regions_; }

private:
    std::vector<uint8_t> data_;
    std::vector<MappedRegion> regions_;
};
