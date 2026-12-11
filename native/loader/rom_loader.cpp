#include "rom_loader.h"
#include "logger.h"
#include "memory.h"
#include "partition_fs.h"
#include "nso_loader.h"
#include "nro_loader.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t readLe64(const uint8_t* p) {
    return static_cast<uint64_t>(readLe32(p)) |
           (static_cast<uint64_t>(readLe32(p + 4)) << 32);
}

std::string sanitizeAsciiTitle(const uint8_t* data, size_t maxLen) {
    std::string out;
    for (size_t i = 0; i < maxLen && out.size() < 48; ++i) {
        uint8_t c = data[i];
        if (c == 0) break;
        if (c >= 32 && c <= 126) {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}
} // namespace

std::string formatSizeHuman(uint64_t bytes) {
    std::ostringstream oss;
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        oss << std::fixed << std::setprecision(2)
            << (static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0)) << " GB";
    } else if (bytes >= 1024ULL * 1024ULL) {
        oss << std::fixed << std::setprecision(1)
            << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MB";
    } else if (bytes >= 1024ULL) {
        oss << (bytes / 1024ULL) << " KB";
    } else {
        oss << bytes << " B";
    }
    return oss.str();
}

RomInfo inspectRomFile(const std::string& path) {
    RomInfo info;
    info.path = path;

    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f.is_open()) {
        return info;
    }

    std::streamsize sz = f.tellg();
    if (sz < 0) {
        return info;
    }

    info.ok = true;
    info.sizeBytes = static_cast<uint64_t>(sz);
    info.format = "Binario/Raw";

    f.seekg(0, std::ios::beg);
    uint8_t hdr[16]{};
    if (info.sizeBytes >= 16) {
        f.read(reinterpret_cast<char*>(hdr), 16);
    }

    if (info.sizeBytes >= 16 && std::memcmp(hdr, "PFS0", 4) == 0) {
        info.format = "PFS0/NSP";
        uint32_t fileCount = readLe32(hdr + 4);
        uint32_t strTableSize = readLe32(hdr + 8);
        uint64_t tableStart = 16ULL;
        uint64_t entrySize = 24ULL;
        uint64_t totalTableBytes = static_cast<uint64_t>(fileCount) * entrySize + strTableSize;
        uint64_t dataBase = 16ULL + totalTableBytes;

        if (fileCount > 0 && fileCount <= 256 && dataBase <= info.sizeBytes &&
            totalTableBytes <= static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
            std::vector<uint8_t> tableBuf(static_cast<size_t>(totalTableBytes));
            f.seekg(static_cast<std::streamoff>(tableStart), std::ios::beg);
            if (f.read(reinterpret_cast<char*>(tableBuf.data()), static_cast<std::streamsize>(totalTableBytes))) {
                const size_t namesBase = static_cast<size_t>(fileCount) * static_cast<size_t>(entrySize);
                const char* strBase = reinterpret_cast<const char*>(tableBuf.data() + namesBase);
                for (uint32_t i = 0; i < fileCount; ++i) {
                    const uint8_t* e = tableBuf.data() + static_cast<size_t>(i) * static_cast<size_t>(entrySize);
                    const uint64_t relOff = readLe64(e);
                    const uint64_t fSize = readLe64(e + 8);
                    const uint32_t nameOff = readLe32(e + 16);

                    // Reject malformed entries before using their offsets or names.
                    if (relOff > info.sizeBytes - dataBase ||
                        fSize > info.sizeBytes - dataBase - relOff ||
                        nameOff >= strTableSize) {
                        continue;
                    }
                    const char* nameStart = strBase + nameOff;
                    const size_t nameRemaining = static_cast<size_t>(strTableSize - nameOff);
                    const void* nameEnd = std::memchr(nameStart, '\0', nameRemaining);
                    if (!nameEnd) continue;
                    const size_t nameLength = static_cast<const char*>(nameEnd) - nameStart;
                    if (nameLength == 0) continue;

                    Pfs0Entry pe;
                    pe.name.assign(nameStart, nameLength);
                    pe.offset = dataBase + relOff; // validated above, so addition cannot overflow
                    pe.size = fSize;
                    info.pfs0Entries.push_back(pe);

                    bool isNcaName = pe.name.size() >= 4 &&
                        pe.name.compare(pe.name.size() - 4, 4, ".nca") == 0;
                    bool isRomfsName = pe.name.find("romfs") != std::string::npos ||
                        pe.name.find("RomFS") != std::string::npos;

                    uint8_t entryMagic[4]{};
                    bool hasMagic = false;
                    if (fSize >= 8 && pe.offset + 8 <= info.sizeBytes) {
                        std::streampos prevPos = f.tellg();
                        f.seekg(static_cast<std::streamoff>(pe.offset), std::ios::beg);
                        if (f.read(reinterpret_cast<char*>(entryMagic), 4)) {
                            hasMagic = true;
                        }
                        if (prevPos != std::streampos(-1)) {
                            f.clear();
                            f.seekg(prevPos);
                        }
                    }

                    bool isNcaMagic = hasMagic &&
                        (std::memcmp(entryMagic, "NCA3", 4) == 0 ||
                         std::memcmp(entryMagic, "NCA2", 4) == 0 ||
                         std::memcmp(entryMagic, "NCA0", 4) == 0);
                    bool isRomfsMagic = hasMagic && std::memcmp(entryMagic, "IVFC", 4) == 0;

                    if (isNcaName || isNcaMagic) {
                        ++info.ncaCount;
                        NcaInfo nca;
                        if (readNcaHeader(f, pe.offset, fSize, nca)) {
                            // Connect the NCA section table to the plaintext PFS0 reader.
                            // Encrypted sections are reported as unavailable, never guessed as executables.
                            for (auto& section : nca.sections) {
                                if (!section.present || section.offset > fSize ||
                                    section.size > fSize - section.offset) continue;
                                const uint64_t absolute = pe.offset + section.offset;
                                if (absolute < pe.offset) continue;
                                char magic[4]{};
                                f.clear();
                                f.seekg(static_cast<std::streamoff>(absolute), std::ios::beg);
                                if (!f.read(magic, sizeof(magic))) continue;
                                if (std::memcmp(magic, "PFS0", 4) == 0) {
                                    PartitionFsInfo pfs;
                                    if (readPartitionFs(f, absolute, section.size, pfs)) {
                                        section.filesystemParsed = true;
                                        section.filesystemEntryCount = pfs.entryCount;
                                        section.filesystemEntries.reserve(pfs.entries.size());
                                        for (const auto& entry : pfs.entries) {
                                            NcaFilesystemEntry indexed;
                                            indexed.name = entry.name;
                                            indexed.offset = entry.offset;
                                            indexed.size = entry.size;
                                            section.filesystemEntries.push_back(std::move(indexed));
                                            const NcaProgramFileKind kind = classifyNcaProgramFile(entry.name);
                                            if (kind != NcaProgramFileKind::None) {
                                                NcaProgramFile candidate;
                                                candidate.kind = kind;
                                                candidate.sectionIndex = section.index;
                                                candidate.name = entry.name;
                                                candidate.offset = entry.offset;
                                                candidate.size = entry.size;
                                                nca.programFiles.push_back(std::move(candidate));
                                            }
                                        }
                                        section.status = "PartitionFS analisado; " +
                                            std::to_string(section.filesystemEntries.size()) +
                                            " entradas indexadas";
                                    } else {
                                        section.status = pfs.status;
                                    }
                                } else {
                                    section.status = "Seção identificada; conteúdo não está em PFS0 legível";
                                }
                            }
                            info.ncaEntries.push_back(nca);
                        } else {
                            nca.fileOffset = pe.offset;
                            nca.fileSize = fSize;
                            nca.status = "NCA identificado; cabeçalho não validado";
                            info.ncaEntries.push_back(nca);
                        }
                    }
                    if (isRomfsName || isRomfsMagic) {
                        ++info.romfsCount;
                    }

                    if (pe.name == "control.nacp" && fSize >= 0x3020 && pe.offset + 0x3020 <= info.sizeBytes) {
                        uint8_t nacpChunk[0x100]{};
                        f.seekg(static_cast<std::streamoff>(pe.offset + 0x3000), std::ios::beg);
                        if (f.read(reinterpret_cast<char*>(nacpChunk), sizeof(nacpChunk))) {
                            info.titleName = sanitizeAsciiTitle(nacpChunk, sizeof(nacpChunk));
                        }
                    }
                }
            }
        }
    }

    return info;
}

std::string summarizePfs0Entries(const RomInfo& rom) {
    if (rom.pfs0Entries.empty()) return "nenhuma";
    std::ostringstream oss;
    size_t limit = std::min<size_t>(rom.pfs0Entries.size(), 5);
    for (size_t i = 0; i < limit; ++i) {
        if (i > 0) oss << ", ";
        oss << rom.pfs0Entries[i].name << " (" << formatSizeHuman(rom.pfs0Entries[i].size) << ")";
    }
    if (rom.pfs0Entries.size() > limit) {
        oss << ", +" << (rom.pfs0Entries.size() - limit) << " mais";
    }
    return oss.str();
}

bool loadPfs0EntryToMemory(
    const std::string& path,
    const RomInfo& rom,
    size_t entryIndex,
    Memory& mem,
    uint64_t dstAddr,
    size_t* outLoadedBytes) {
    if (outLoadedBytes) *outLoadedBytes = 0;
    if (!rom.ok || entryIndex >= rom.pfs0Entries.size()) return false;

    const Pfs0Entry& e = rom.pfs0Entries[entryIndex];
    if (e.size == 0 || e.offset > rom.sizeBytes || e.size > rom.sizeBytes - e.offset) return false;
    if (!mem.inBounds(dstAddr, static_cast<size_t>(std::min<uint64_t>(e.size, mem.size())))) return false;

    if (dstAddr >= mem.size()) return false;
    size_t toRead = static_cast<size_t>(std::min<uint64_t>(e.size, mem.size() - static_cast<size_t>(dstAddr)));
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;

    f.seekg(static_cast<std::streamoff>(e.offset), std::ios::beg);
    std::vector<uint8_t> buf(toRead);
    if (!f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(toRead))) {
        return false;
    }

    if (!mem.writeBytes(dstAddr, buf.data(), toRead)) {
        return false;
    }
    if (outLoadedBytes) *outLoadedBytes = toRead;
    return true;
}

bool loadMainExecutable(
    const std::string& path,
    const RomInfo& rom,
    Memory& mem,
    uint64_t dstAddr,
    std::string* outEntryName,
    size_t* outLoadedBytes,
    uint64_t* outEntryPoint) {
    if (outEntryName) outEntryName->clear();
    if (outLoadedBytes) *outLoadedBytes = 0;
    if (!rom.ok) return false;

    // Also accept a standalone homebrew NRO/NSO selected directly from storage.
    if (rom.pfs0Entries.empty()) {
        if (rom.sizeBytes == 0 || rom.sizeBytes > std::numeric_limits<size_t>::max() ||
            rom.sizeBytes > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max()))
            return false;
        std::ifstream raw(path, std::ios::binary);
        if (!raw.is_open()) return false;
        std::vector<uint8_t> image(static_cast<size_t>(rom.sizeBytes));
        if (!raw.read(reinterpret_cast<char*>(image.data()), static_cast<std::streamsize>(image.size())))
            return false;
        NroHeaderInfo nroInfo;
        if (NroLoader::parseHeader(image, nroInfo) &&
            NroLoader::mapIntoMemory(image, dstAddr, mem, &nroInfo)) {
            if (outEntryName) *outEntryName = "standalone.nro";
            if (outLoadedBytes) *outLoadedBytes = static_cast<size_t>(nroInfo.textSize) +
                nroInfo.roSize + nroInfo.dataSize + nroInfo.bssSize;
            if (outEntryPoint) *outEntryPoint = dstAddr + nroInfo.textOffset;
            return true;
        }
        NsoHeaderInfo nsoInfo;
        if (NsoLoader::parseHeader(image, nsoInfo) &&
            NsoLoader::mapIntoMemory(image, dstAddr, mem, &nsoInfo)) {
            if (outEntryName) *outEntryName = "standalone.nso";
            if (outLoadedBytes) *outLoadedBytes = static_cast<size_t>(nsoInfo.textSize) +
                nsoInfo.roSize + nsoInfo.dataSize;
            if (outEntryPoint) *outEntryPoint = dstAddr + nsoInfo.textMemOffset;
            return true;
        }
        return false;
    }

    // Load standalone homebrew NRO images from PFS0 containers.
    std::vector<size_t> nroCandidates;
    for(size_t i=0;i<rom.pfs0Entries.size();++i){const auto& n=rom.pfs0Entries[i].name;if(n.size()>=4&&n.compare(n.size()-4,4,".nro")==0)nroCandidates.push_back(i);}
    if(!nroCandidates.empty()){
      std::ifstream nf(path,std::ios::binary); if(!nf.is_open())return false;
      for(size_t i:nroCandidates){const auto& e=rom.pfs0Entries[i];
       if(e.size>SIZE_MAX||e.offset>rom.sizeBytes||e.size>rom.sizeBytes-e.offset||e.offset>uint64_t(std::numeric_limits<std::streamoff>::max())||e.size>uint64_t(std::numeric_limits<std::streamsize>::max()))continue;
       nf.clear();nf.seekg(static_cast<std::streamoff>(e.offset),std::ios::beg);std::vector<uint8_t> image(static_cast<size_t>(e.size));
       if(image.empty()||!nf.read(reinterpret_cast<char*>(image.data()),static_cast<std::streamsize>(image.size())))continue;
       NroHeaderInfo h;if(!NroLoader::parseHeader(image,h)||!NroLoader::mapIntoMemory(image,dstAddr,mem,&h))continue;
       if(outEntryName)*outEntryName=e.name;
       if(outLoadedBytes)*outLoadedBytes=size_t(h.textSize)+h.roSize+h.dataSize+h.bssSize;
       if(outEntryPoint)*outEntryPoint=dstAddr+h.textOffset;
       return true;
      }
    }
    // Prefer the conventional ExeFS "main", then try every .nso module.
    // A malformed first candidate must not hide a later valid executable.
    std::vector<size_t> candidates;
    candidates.reserve(rom.pfs0Entries.size());
    for (size_t i = 0; i < rom.pfs0Entries.size(); ++i) {
        if (rom.pfs0Entries[i].name == "main") candidates.push_back(i);
    }
    for (size_t i = 0; i < rom.pfs0Entries.size(); ++i) {
        const std::string& n = rom.pfs0Entries[i].name;
        const bool isNso = n.size() >= 4 && n.compare(n.size() - 4, 4, ".nso") == 0;
        if (isNso) candidates.push_back(i);
    }
    if (candidates.empty()) return false;

    std::ifstream input(path, std::ios::binary);
    if (!input.is_open()) return false;
    for (const size_t index : candidates) {
        const Pfs0Entry& selected = rom.pfs0Entries[index];
        if (selected.size < 0x6C ||
            selected.size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
            selected.offset > rom.sizeBytes || selected.size > rom.sizeBytes - selected.offset ||
            selected.offset > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
            selected.size > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max())) {
            continue;
        }

        input.clear();
        input.seekg(static_cast<std::streamoff>(selected.offset), std::ios::beg);
        std::vector<uint8_t> bytes(static_cast<size_t>(selected.size));
        if (!input.read(reinterpret_cast<char*>(bytes.data()),
                        static_cast<std::streamsize>(bytes.size()))) {
            continue;
        }

        NsoHeaderInfo nsoInfo;
        if (!NsoLoader::parseHeader(bytes, nsoInfo)) continue;
        if (!NsoLoader::mapIntoMemory(bytes, dstAddr, mem, &nsoInfo)) continue;

        if (outEntryName) *outEntryName = selected.name;
        if (outLoadedBytes) *outLoadedBytes = static_cast<size_t>(nsoInfo.textSize) +
            static_cast<size_t>(nsoInfo.roSize) + static_cast<size_t>(nsoInfo.dataSize);
        if (outEntryPoint) *outEntryPoint = dstAddr + nsoInfo.textMemOffset;
        return true;
    }

    // A plaintext Program NCA can expose its ExeFS as a PFS0 section.
    // readNcaHeader/inspectRomFile already index those files with absolute
    // container offsets; encrypted sections are deliberately absent from this
    // list and are never treated as executable bytes.
    std::vector<const NcaProgramFile*> ncaCandidates;
    for (const NcaInfo& nca : rom.ncaEntries) {
        if (!nca.recognized || nca.contentType != NcaContentType::Program) continue;
        for (const NcaProgramFile& programFile : nca.programFiles) {
            if (programFile.kind == NcaProgramFileKind::MainExecutable ||
                programFile.kind == NcaProgramFileKind::NsoModule) {
                ncaCandidates.push_back(&programFile);
            }
        }
    }
    std::stable_sort(ncaCandidates.begin(), ncaCandidates.end(),
        [](const NcaProgramFile* a, const NcaProgramFile* b) {
            return a->kind == NcaProgramFileKind::MainExecutable &&
                   b->kind != NcaProgramFileKind::MainExecutable;
        });
    if (!ncaCandidates.empty()) {
        std::ifstream ncaInput(path, std::ios::binary);
        if (!ncaInput.is_open()) return false;
        for (const NcaProgramFile* candidate : ncaCandidates) {
            if (candidate->size < 0x6C ||
                candidate->size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
                candidate->offset > rom.sizeBytes ||
                candidate->size > rom.sizeBytes - candidate->offset ||
                candidate->offset > static_cast<uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
                candidate->size > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max())) {
                continue;
            }
            ncaInput.clear();
            ncaInput.seekg(static_cast<std::streamoff>(candidate->offset), std::ios::beg);
            std::vector<uint8_t> bytes(static_cast<size_t>(candidate->size));
            if (!ncaInput.read(reinterpret_cast<char*>(bytes.data()),
                               static_cast<std::streamsize>(bytes.size()))) continue;
            NsoHeaderInfo nsoInfo;
            if (!NsoLoader::parseHeader(bytes, nsoInfo) ||
                !NsoLoader::mapIntoMemory(bytes, dstAddr, mem, &nsoInfo)) continue;
            if (outEntryName) *outEntryName = "NCA/ExeFS:" + candidate->name;
            if (outLoadedBytes) *outLoadedBytes = static_cast<size_t>(nsoInfo.textSize) +
                static_cast<size_t>(nsoInfo.roSize) + static_cast<size_t>(nsoInfo.dataSize);
            if (outEntryPoint) *outEntryPoint = dstAddr + nsoInfo.textMemOffset;
            return true;
        }
    }

    // NRO and encrypted NCA payloads are not interpreted as NSO.
    return false;
}

bool loadMainExecutable(
    const std::string& path,
    Memory& mem,
    uint64_t dstAddr,
    std::string* outEntryName,
    size_t* outLoadedBytes,
    uint64_t* outEntryPoint) {
    RomInfo rom = inspectRomFile(path);
    return loadMainExecutable(path, rom, mem, dstAddr, outEntryName, outLoadedBytes, outEntryPoint);
}
