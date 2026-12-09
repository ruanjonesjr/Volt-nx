#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class Memory {
public:
    static constexpr size_t kDefaultSize = 16U * 1024U * 1024U; // 16 MB

    explicit Memory(size_t size = kDefaultSize);

    size_t size() const { return data_.size(); }
    bool inBounds(uint64_t addr, size_t len) const;

    uint8_t read8(uint64_t addr) const;
    uint32_t read32(uint64_t addr) const;
    bool readBytes(uint64_t addr, uint8_t* dst, size_t len) const;

    void write8(uint64_t addr, uint8_t val);
    void write32(uint64_t addr, uint32_t val);
    bool writeBytes(uint64_t addr, const uint8_t* src, size_t len);

    std::string regionName(uint64_t addr) const;

private:
    std::vector<uint8_t> data_;
};
