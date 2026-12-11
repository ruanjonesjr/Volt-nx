#include "partition_fs.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <utility>
#include <limits>
#include <istream>
#include <vector>

namespace {
uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
        (static_cast<uint32_t>(p[1])<<8) |
        (static_cast<uint32_t>(p[2])<<16) |
        (static_cast<uint32_t>(p[3])<<24);
}
uint64_t le64(const uint8_t* p) {
    return static_cast<uint64_t>(le32(p)) |
        (static_cast<uint64_t>(le32(p+4))<<32);
}
}

bool readPartitionFs(std::istream& stream,uint64_t regionOffset,
                     uint64_t regionSize,PartitionFsInfo& out) {
    out=PartitionFsInfo{};
    out.regionOffset=regionOffset;
    out.regionSize=regionSize;
    constexpr uint64_t headerSize=16;
    constexpr uint64_t entrySize=24;
    if(regionOffset>static_cast<uint64_t>(INT64_MAX) ||
       regionSize>static_cast<uint64_t>(INT64_MAX)-regionOffset ||
       regionSize<headerSize) {
        out.status="Região PartitionFS inválida ou pequena demais";
        return false;
    }
    std::array<uint8_t,16> header{};
    stream.clear();
    stream.seekg(static_cast<std::streamoff>(regionOffset),std::ios::beg);
    if(!stream.read(reinterpret_cast<char*>(header.data()),header.size())) {
        out.status="Falha ao ler cabeçalho PartitionFS";
        return false;
    }
    if(header[0]!='P'||header[1]!='F'||header[2]!='S'||header[3]!='0') {
        out.status="Assinatura PFS0 ausente (seção pode estar cifrada)";
        return false;
    }
    const uint32_t count=le32(header.data()+4);
    const uint32_t stringsSize=le32(header.data()+8);
    if(count>4096) {
        out.status="Quantidade de entradas PartitionFS excede o limite";
        return false;
    }
    if(static_cast<uint64_t>(count) >
       (std::numeric_limits<uint64_t>::max()-headerSize-stringsSize)/entrySize) {
        out.status="Tabelas PartitionFS excedem os limites numéricos";
        return false;
    }
    const uint64_t entriesBytes=static_cast<uint64_t>(count)*entrySize;
    const uint64_t dataBase=headerSize+entriesBytes+stringsSize;
    if(dataBase>regionSize) {
        out.status="Tabelas PartitionFS ultrapassam a região";
        return false;
    }
    std::vector<uint8_t> table(static_cast<size_t>(entriesBytes+stringsSize));
    if(!table.empty() &&
       !stream.read(reinterpret_cast<char*>(table.data()),static_cast<std::streamsize>(table.size()))) {
        out.status="Tabela PartitionFS incompleta";
        return false;
    }
    const uint8_t* strings = stringsSize ? table.data()+static_cast<size_t>(entriesBytes) : nullptr;
    out.entryCount=count;
    out.entries.reserve(count);
    for(uint32_t i=0;i<count;i++) {
        const uint8_t* e=table.data()+static_cast<size_t>(i)*entrySize;
        const uint64_t rel=le64(e);
        const uint64_t size=le64(e+8);
        const uint32_t nameOff=le32(e+16);
        if(nameOff>=stringsSize) {
            out.status="Índice de nome PartitionFS fora da tabela";
            out.entries.clear();
            return false;
        }
        const uint8_t* nameStart=strings+nameOff;
        const size_t remaining=static_cast<size_t>(stringsSize-nameOff);
        const void* terminator=std::memchr(nameStart,0,remaining);
        if(!terminator) {
            out.status="Nome PartitionFS sem terminador";
            out.entries.clear();
            return false;
        }
        const size_t nameLen=static_cast<const uint8_t*>(terminator)-nameStart;
        if(rel>regionSize-dataBase || size>regionSize-dataBase-rel) {
            out.status="Arquivo PartitionFS ultrapassa a região";
            out.entries.clear();
            return false;
        }
        PartitionFsEntry item;
        item.name.assign(reinterpret_cast<const char*>(nameStart),nameLen);
        item.offset=regionOffset+dataBase+rel;
        item.size=size;
        out.entries.push_back(std::move(item));
    }
    out.valid=true;
    out.status="PartitionFS/PFS0 analisado; arquivos indexados";
    return true;
}
