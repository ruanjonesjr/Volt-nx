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
bool roundPage(size_t value, uint64_t& rounded) {
    if (value > UINT64_MAX - (kPageSize - 1ULL)) return false;
    rounded = (static_cast<uint64_t>(value) + kPageSize - 1ULL) & ~(kPageSize - 1ULL);
    return true;
}
}

bool GuestProcess::prepareStack(Memory& memory, size_t requestedSize,
                                uint64_t& stackBase, uint64_t& stackTop) {
    uint64_t roundedSize = 0;
    if (requestedSize < kPageSize || !roundPage(requestedSize, roundedSize) ||
        roundedSize > memory.size()) return false;
    stackTop = alignDown(static_cast<uint64_t>(memory.size()), 16ULL);
    if (stackTop < roundedSize) return false;
    stackBase = alignDown(stackTop - roundedSize, kPageSize);
    stackTop = stackBase + roundedSize;
    return memory.mapRegion(stackBase, static_cast<size_t>(roundedSize),
                            "guest_main_stack", false);
}

bool GuestProcess::loadNro(const std::vector<uint8_t>& image, Memory& memory,
                           const GuestProcessConfig& config) {
    if (info_.loaded || config.imageBase == 0 || config.stackSize < kPageSize) return false;
    NroHeaderInfo header{};
    if (!NroLoader::parseHeader(image, header)) return false;

    const uint64_t textEnd = uint64_t(header.textOffset) + header.textSize;
    const uint64_t roEnd = uint64_t(header.roOffset) + header.roSize;
    const uint64_t dataEnd = uint64_t(header.dataOffset) + header.dataSize;
    if (dataEnd > UINT64_MAX - header.bssSize) return false;
    const uint64_t imageSpan = std::max(textEnd, std::max(roEnd, dataEnd + header.bssSize));
    uint64_t stackRounded = 0;
    if (!roundPage(config.stackSize, stackRounded) ||
        config.imageBase > UINT64_MAX - imageSpan ||
        config.imageBase + imageSpan > memory.size() ||
        stackRounded > memory.size() ||
        memory.size() - stackRounded < config.imageBase + imageSpan ||
        !memory.isRegionAvailable(config.imageBase, static_cast<size_t>(imageSpan))) return false;

    const size_t checkpoint = memory.checkpoint();
    uint64_t stackBase = 0, stackTop = 0;
    if (!NroLoader::mapIntoMemory(image, config.imageBase, memory, &header) ||
        !prepareStack(memory, config.stackSize, stackBase, stackTop)) {
        memory.rollback(checkpoint);
        return false;
    }
    const uint64_t entry = config.imageBase + header.textOffset;
    if (!memory.isExecutable(entry, 4U)) {
        memory.rollback(checkpoint);
        return false;
    }

    info_.loaded = true;
    info_.format = GuestExecutableFormat::Nro;
    info_.imageBase = config.imageBase;
    info_.entryPoint = entry;
    info_.stackBase = stackBase;
    info_.stackTop = stackTop;
    info_.imageBytes = header.textSize + header.roSize + header.dataSize + header.bssSize;
    info_.moduleName = "homebrew.nro";
    mainThread_.reset(entry, stackTop);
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
    uint64_t stackRounded = 0;
    if (imageSpan == 0 || !roundPage(config.stackSize, stackRounded) ||
        config.imageBase > UINT64_MAX - imageSpan ||
        config.imageBase + imageSpan > memory.size() ||
        stackRounded > memory.size() ||
        memory.size() - stackRounded < config.imageBase + imageSpan ||
        !memory.isRegionAvailable(config.imageBase, static_cast<size_t>(imageSpan))) return false;

    const size_t checkpoint = memory.checkpoint();
    uint64_t stackBase = 0, stackTop = 0;
    if (!NsoLoader::mapIntoMemory(image, config.imageBase, memory, &header) ||
        !prepareStack(memory, config.stackSize, stackBase, stackTop)) {
        memory.rollback(checkpoint);
        return false;
    }
    const uint64_t entry = config.imageBase + header.textMemOffset;
    if (!memory.isExecutable(entry, 4U)) {
        memory.rollback(checkpoint);
        return false;
    }

    info_.loaded = true;
    info_.format = GuestExecutableFormat::Nso;
    info_.imageBase = config.imageBase;
    info_.entryPoint = entry;
    info_.stackBase = stackBase;
    info_.stackTop = stackTop;
    info_.imageBytes = header.textSize + header.roSize + header.dataSize;
    info_.moduleName = "main.nso";
    mainThread_.reset(entry, stackTop);
    return true;
}

bool GuestProcess::loadFile(const std::string& path, const RomInfo& rom, Memory& memory,
                            const GuestProcessConfig& config, std::string* entryName) {
    if (info_.loaded || config.imageBase == 0 || config.stackSize < kPageSize) return false;

    const size_t checkpoint = memory.checkpoint();
    uint64_t stackBase = 0, stackTop = 0;
    if (!prepareStack(memory, config.stackSize, stackBase, stackTop)) {
        memory.rollback(checkpoint);
        return false;
    }

    std::string selectedName;
    size_t loadedBytes = 0;
    uint64_t entryPoint = 0;
    if (!loadMainExecutable(path, rom, memory, config.imageBase,
                            &selectedName, &loadedBytes, &entryPoint) ||
        entryPoint == 0 || !memory.isExecutable(entryPoint, 4U)) {
        memory.rollback(checkpoint);
        return false;
    }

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
