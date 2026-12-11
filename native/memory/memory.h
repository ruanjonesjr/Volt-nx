#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct MappedRegion {
    uint64_t base = 0;
    size_t size = 0;
    std::string name;
    bool executable = false;
};

class Memory {
public:
    static constexpr size_t kDefaultSize = 16U * 1024U * 1024U;

    explicit Memory(size_t size = kDefaultSize);

    size_t size() const { return data_.size(); }
    size_t capacity() const { return data_.capacity(); }
    bool inBounds(uint64_t addr, size_t len) const;
    bool isRegionAvailable(uint64_t addr, size_t len) const;
    bool mapRegion(uint64_t addr, size_t len, const std::string& name,
                   bool executable = false);
    const std::vector<MappedRegion>& regions() const { return regions_; }

    uint8_t read8(uint64_t addr) const;
    uint32_t read32(uint64_t addr) const;
    size_t readBytes(uint64_t addr, uint8_t* dst, size_t len) const;

    void write8(uint64_t addr, uint8_t val);
    void write32(uint64_t addr, uint32_t val);
    size_t writeBytes(uint64_t addr, const uint8_t* src, size_t len);

    std::string regionName(uint64_t addr) const;

private:
    std::vector<uint8_t> data_;
    std::vector<MappedRegion> regions_;
};
