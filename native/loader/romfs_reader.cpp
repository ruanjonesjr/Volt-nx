#include "romfs_reader.h"
#include <array>
#include <cstring>
#include <istream>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
uint32_t r32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
        (static_cast<uint32_t>(p[1])<<8) |
        (static_cast<uint32_t>(p[2])<<16) |
        (static_cast<uint32_t>(p[3])<<24);
}
uint64_t r64(const uint8_t* p) {
    return static_cast<uint64_t>(r32(p)) |
        (static_cast<uint64_t>(r32(p+4))<<32);
}
bool readAt(std::istream& s,uint64_t off,uint8_t* dst,size_t n) {
    if(off>static_cast<uint64_t>(INT64_MAX)) return false;
    s.clear(); s.seekg(static_cast<std::streamoff>(off),std::ios::beg);
    return static_cast<bool>(s.read(reinterpret_cast<char*>(dst),static_cast<std::streamsize>(n)));
}
}

bool readRomFs(std::istream& stream,uint64_t regionOffset,uint64_t regionSize,RomFsInfo& out) {
    out=RomFsInfo{};
    out.regionOffset=regionOffset; out.regionSize=regionSize;
    constexpr uint64_t headerSize=0x50;
    constexpr uint32_t none=0xFFFFFFFFU;
    if(regionOffset>static_cast<uint64_t>(INT64_MAX) ||
       regionSize>static_cast<uint64_t>(INT64_MAX)-regionOffset || regionSize<headerSize) {
        out.status="Região RomFS inválida ou pequena demais"; return false;
    }
    std::array<uint8_t,headerSize> h{};
    if(!readAt(stream,regionOffset,h.data(),h.size())) {
        out.status="Falha ao ler cabeçalho RomFS"; return false;
    }
    const uint64_t declared=r64(h.data());
    const uint64_t dirMetaOff=r64(h.data()+0x18), dirMetaSize=r64(h.data()+0x20);
    const uint64_t fileMetaOff=r64(h.data()+0x38), fileMetaSize=r64(h.data()+0x40);
    const uint64_t fileDataOff=r64(h.data()+0x48);
    if(declared<headerSize || declared>regionSize ||
       dirMetaOff>declared || dirMetaSize>declared-dirMetaOff ||
       fileMetaOff>declared || fileMetaSize>declared-fileMetaOff ||
       fileDataOff>declared) {
        out.status="Offsets ou tamanhos do cabeçalho RomFS fora dos limites"; return false;
    }
    if(dirMetaSize<0x18 || fileMetaSize<0x20) {
        out.status="Tabelas de metadados RomFS incompletas"; return false;
    }
    const uint64_t dirBase=regionOffset+dirMetaOff;
    const uint64_t fileBase=regionOffset+fileMetaOff;
    const uint64_t fileDataBase=regionOffset+fileDataOff;
    std::unordered_set<uint32_t> visitedDirs,visitedFiles;
    std::vector<uint32_t> pendingDirs{0};
    size_t budget=100000;
    while(!pendingDirs.empty() && budget) {
        uint32_t dir=pendingDirs.back(); pendingDirs.pop_back();
        if(dir==none || !visitedDirs.insert(dir).second) continue;
        --budget;
        if(dir>dirMetaSize || 0x18>dirMetaSize-dir) {
            out.status="Nó de diretório RomFS fora da tabela"; out.files.clear(); return false;
        }
        std::array<uint8_t,0x18> node{};
        if(!readAt(stream,dirBase+dir,node.data(),node.size())) {
            out.status="Falha ao ler nó de diretório RomFS"; out.files.clear(); return false;
        }
        const uint32_t siblingDir=r32(node.data()+4);
        const uint32_t childDir=r32(node.data()+8), childFile=r32(node.data()+12);
        const uint32_t nameLen=r32(node.data()+20);
        if(nameLen>dirMetaSize-dir-0x18) {
            out.status="Nome de diretório RomFS fora da tabela"; out.files.clear(); return false;
        }
        if(siblingDir!=none) pendingDirs.push_back(siblingDir);
        if(childDir!=none) pendingDirs.push_back(childDir);
        uint32_t current=childFile;
        while(current!=none && budget) {
            if(!visitedFiles.insert(current).second) break;
            --budget;
            if(current>fileMetaSize || 0x20>fileMetaSize-current) {
                out.status="Nó de arquivo RomFS fora da tabela"; out.files.clear(); return false;
            }
            std::array<uint8_t,0x20> fnode{};
            if(!readAt(stream,fileBase+current,fnode.data(),fnode.size())) {
                out.status="Falha ao ler nó de arquivo RomFS"; out.files.clear(); return false;
            }
            const uint32_t sibling=r32(fnode.data()+4);
            const uint64_t dataRel=r64(fnode.data()+8), dataSize=r64(fnode.data()+16);
            const uint32_t fileNameLen=r32(fnode.data()+28);
            if(fileNameLen>fileMetaSize-current-0x20 ||
               dataRel>declared-fileDataOff || dataSize>declared-fileDataOff-dataRel) {
                out.status="Nome ou dados de arquivo RomFS fora dos limites"; out.files.clear(); return false;
            }
            std::vector<uint8_t> name(fileNameLen);
            if(fileNameLen && !readAt(stream,fileBase+current+0x20,name.data(),name.size())) {
                out.status="Falha ao ler nome de arquivo RomFS"; out.files.clear(); return false;
            }
            RomFsFile item;
            if(!name.empty()) item.name.assign(reinterpret_cast<const char*>(name.data()),name.size());
            item.offset=fileDataBase+dataRel; item.size=dataSize;
            out.files.push_back(std::move(item));
            current=sibling;
        }
    }
    if(!budget) { out.status="Limite de nós RomFS excedido"; out.files.clear(); return false; }
    out.fileDataOffset=fileDataBase-regionOffset;
    out.valid=true; out.status="Metadados RomFS analisados; arquivos indexados";
    return true;
}
