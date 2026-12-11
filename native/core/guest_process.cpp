#include "guest_process.h"
#include "memory.h"
#include "nro_loader.h"
#include "nso_loader.h"
#include "rom_loader.h"
#include <algorithm>
#include <limits>

namespace {
constexpr uint64_t kPageSize = 0x1000ULL;
uint64_t alignDown(uint64_t value, uint64_t alignment) {
    return value & ~(alignment - 1ULL);
}
}

bool GuestProcess::prepareStack(Memory& memory, size_t requestedSize,
                                uint64_t& stackBase, uint64_t& stackTop) {
    if (requestedSize < kPageSize || requestedSize > memory.size()) return false;
    const uint64_t roundedSize =
        (static_cast<uint64_t>(requestedSize) + kPageSize - 1ULL) & ~(kPageSize - 1ULL);
    if (roundedSize > memory.size()) return false;
    stackTop = alignDown(static_cast<uint64_t>(memory.size()), 16ULL);
    if (stackTop < roundedSize) return false;
    stackBase = alignDown(stackTop - roundedSize, kPageSize);
    stackTop = stackBase + roundedSize;
    if (!memory.isRegionAvailable(stackBase, static_cast<size_t>(roundedSize))) return false;
    memory.mapRegion(stackBase, static_cast<size_t>(roundedSize), "guest_main_stack", false);
    return true;
}

bool GuestProcess::loadNro(const std::vector<uint8_t>& image, Memory& memory,
                           const GuestProcessConfig& config) {
    if (info_.loaded || config.imageBase == 0 || config.stackSize < kPageSize) return false;
    NroHeaderInfo header{};
    if (!NroLoader::parseHeader(image, header)) return false;

    uint64_t stackBase = 0, stackTop = 0;
    const uint64_t imageEnd = static_cast<uint64_t>(config.imageBase) +
        std::max<uint64_t>(header.textOffset + uint64_t(header.textSize),
            std::max<uint64_t>(header.roOffset + uint64_t(header.roSize),
                header.dataOffset + uint64_t(header.dataSize) + header.bssSize));
    if (imageEnd < config.imageBase || imageEnd > memory.size() ||
        !memory.isRegionAvailable(config.imageBase,
            static_cast<size_t>(imageEnd - config.imageBase))) return false;
    const uint64_t stackRounded =
        (static_cast<uint64_t>(config.stackSize) + kPageSize - 1ULL) & ~(kPageSize - 1ULL);
    if (stackRounded > memory.size() || memory.size() - stackRounded < imageEnd) return false;

    if (!NroLoader::mapIntoMemory(image, config.imageBase, memory, &header)) return false;
    if (!prepareStack(memory, config.stackSize, stackBase, stackTop)) return false;

    info_.loaded = true;
    info_.format = GuestExecutableFormat::Nro;
    info_.imageBase = config.imageBase;
    info_.entryPoint = config.imageBase + header.textOffset;
    info_.stackBase = stackBase;
    info_.stackTop = stackTop;
    info_.imageBytes = header.textSize + header.roSize + header.dataSize + header.bssSize;
    info_.moduleName = "homebrew.nro";
    mainThread_.reset(info_.entryPoint, stackTop);
    return true;
}

bool GuestProcess::loadNso(const std::vector<uint8_t>& image, Memory& memory,
                           const GuestProcessConfig& config) {
    if (info_.loaded || config.imageBase == 0 || config.stackSize < kPageSize) return false;
    NsoHeaderInfo header{};
    if (!NsoLoader::parseHeader(image, header)) return false;

    const uint64_t textEnd = uint64_t(header.textMemOffset) + header.textSize;
    const uint64_t roEnd = uint64_t(header.roMemOffset) + header.roSize;
    const uint64_t dataEnd = uint64_t(header.dataMemOffset) + header.dataSize;
    const uint64_t imageSpan = std::max(textEnd, std::max(roEnd, dataEnd));
    if (imageSpan == 0 || config.imageBase > UINT64_MAX - imageSpan ||
        config.imageBase + imageSpan > memory.size() ||
        !memory.isRegionAvailable(config.imageBase, static_cast<size_t>(imageSpan))) return false;
    const uint64_t stackRounded =
        (static_cast<uint64_t>(config.stackSize) + kPageSize - 1ULL) & ~(kPageSize - 1ULL);
    if (stackRounded > memory.size() || memory.size() - stackRounded < config.imageBase + imageSpan)
        return false;

    if (!NsoLoader::mapIntoMemory(image, config.imageBase, memory, &header)) return false;
    uint64_t stackBase = 0, stackTop = 0;
    if (!prepareStack(memory, config.stackSize, stackBase, stackTop)) return false;

    info_.loaded = true;
    info_.format = GuestExecutableFormat::Nso;
    info_.imageBase = config.imageBase;
    info_.entryPoint = config.imageBase + header.textMemOffset;
    info_.stackBase = stackBase;
    info_.stackTop = stackTop;
    info_.imageBytes = header.textSize + header.roSize + header.dataSize;
    info_.moduleName = "main.nso";
    mainThread_.reset(info_.entryPoint, stackTop);
    return true;
}

bool GuestProcess::loadFile(const std::string& path, const RomInfo& rom, Memory& memory,
                            const GuestProcessConfig& config, std::string* entryName) {
    if (info_.loaded || config.imageBase == 0 || config.stackSize < kPageSize) return false;
    uint64_t stackBase = 0, stackTop = 0;
    if (!prepareStack(memory, config.stackSize, stackBase, stackTop)) return false;

    std::string selectedName;
    size_t loadedBytes = 0;
    uint64_t entryPoint = 0;
    if (!loadMainExecutable(path, rom, memory, config.imageBase,
                            &selectedName, &loadedBytes, &entryPoint)) return false;
    if (entryPoint == 0 || entryPoint >= memory.size()) return false;

    info_.loaded = true;
    info_.format = (selectedName.size() >= 4 &&
        selectedName.compare(selectedName.size() - 4, 4, ".nro") == 0)
        ? GuestExecutableFormat::Nro : GuestExecutableFormat::Nso;
    info_.imageBase = config.imageBase;
    info_.entryPoint = entryPoint;
    info_.stackBase = stackBase;
    info_.stackTop = stackTop;
    info_.imageBytes = loadedBytes;
    info_.moduleName = selectedName;
    mainThread_.reset(entryPoint, stackTop);
    if (entryName) *entryName = selectedName;
    return true;
}
