#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "cpu_context.h"

class Memory;
struct RomInfo;

enum class GuestExecutableFormat { Nro, Nso };

struct GuestProcessConfig {
    uint64_t imageBase = 0x00100000ULL;
    size_t stackSize = 0x40000U;
    int priority = 32;
};

struct GuestProcessInfo {
    bool loaded = false;
    GuestExecutableFormat format = GuestExecutableFormat::Nro;
    uint64_t imageBase = 0;
    uint64_t entryPoint = 0;
    uint64_t stackBase = 0;
    uint64_t stackTop = 0;
    size_t imageBytes = 0;
    std::string moduleName;
};

class GuestProcess {
public:
    bool loadNro(const std::vector<uint8_t>& image, Memory& memory,
                 const GuestProcessConfig& config = {});
    bool loadNso(const std::vector<uint8_t>& image, Memory& memory,
                 const GuestProcessConfig& config = {});
    bool loadFile(const std::string& path, const RomInfo& rom, Memory& memory,
                  const GuestProcessConfig& config = {}, std::string* entryName = nullptr);

    bool isLoaded() const { return info_.loaded; }
    const GuestProcessInfo& info() const { return info_; }
    const CpuContext& mainThread() const { return mainThread_; }
    CpuContext& mainThread() { return mainThread_; }

private:
    bool prepareStack(Memory& memory, size_t stackSize, uint64_t& stackBase,
                      uint64_t& stackTop);
    GuestProcessInfo info_{};
    CpuContext mainThread_{};
};
