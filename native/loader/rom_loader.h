#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "nca_reader.h"

class Memory;

struct Pfs0Entry {
    std::string name;
    uint64_t offset = 0;
    uint64_t size = 0;
};

struct RomInfo {
    std::string path;
    bool ok = false;
    std::string format = "Desconhecido";
    uint64_t sizeBytes = 0;
    std::string titleName;
    size_t ncaCount = 0;
    size_t romfsCount = 0;
    std::vector<Pfs0Entry> pfs0Entries;
    std::vector<NcaInfo> ncaEntries;
};

std::string formatSizeHuman(uint64_t bytes);
RomInfo inspectRomFile(const std::string& path);
std::string summarizePfs0Entries(const RomInfo& rom);
bool loadPfs0EntryToMemory(
    const std::string& path,
    const RomInfo& rom,
    size_t entryIndex,
    Memory& mem,
    uint64_t dstAddr,
    size_t* outLoadedBytes = nullptr);
bool loadMainExecutable(
    const std::string& path,
    const RomInfo& rom,
    Memory& mem,
    uint64_t dstAddr,
    std::string* outEntryName = nullptr,
    size_t* outLoadedBytes = nullptr,
    uint64_t* outEntryPoint = nullptr);
bool loadMainExecutable(
    const std::string& path,
    Memory& mem,
    uint64_t dstAddr,
    std::string* outEntryName = nullptr,
    size_t* outLoadedBytes = nullptr,
    uint64_t* outEntryPoint = nullptr);
