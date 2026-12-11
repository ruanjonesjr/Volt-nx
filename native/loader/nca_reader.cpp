#include "nca_reader.h"
#include <array>
#include <iomanip>
#include <istream>
#include <sstream>

namespace {
uint64_t le64(const uint8_t* p) {
    uint64_t v=0;
    for(unsigned i=0;i<8;i++) v |= static_cast<uint64_t>(p[i]) << (i*8);
    return v;
}
std::string hexBytes(const uint8_t* p,size_t n) {
    std::ostringstream s;
    s<<std::hex<<std::uppercase<<std::setfill('0');
    for(size_t i=0;i<n;i++) s<<std::setw(2)<<static_cast<unsigned>(p[i]);
    return s.str();
}
}


NcaProgramFileKind classifyNcaProgramFile(const std::string& name) {
    if (name == "main") return NcaProgramFileKind::MainExecutable;
    if (name == "main.npdm") return NcaProgramFileKind::ProcessMetadata;
    if (name.size() >= 4 && name.compare(name.size()-4, 4, ".nso") == 0)
        return NcaProgramFileKind::NsoModule;
    return NcaProgramFileKind::None;
}

std::string ncaFsTypeName(NcaFsType type) {
    switch(type) {
        case NcaFsType::RomFs: return "RomFS";
        case NcaFsType::PartitionFs: return "PartitionFS";
        default: return "Unknown";
    }
}

std::string ncaContentTypeName(NcaContentType type) {
    switch(type) {
        case NcaContentType::Program: return "Program";
        case NcaContentType::Meta: return "Meta";
        case NcaContentType::Control: return "Control";
        case NcaContentType::Manual: return "Manual";
        case NcaContentType::Data: return "Data";
        case NcaContentType::PublicData: return "PublicData";
        default: return "Unknown";
    }
}

bool readNcaHeader(std::istream& stream,uint64_t offset,uint64_t fileSize,NcaInfo& out) {
    out=NcaInfo{};
    out.fileOffset=offset;
    out.fileSize=fileSize;
    constexpr uint64_t kHeaderSize=0xC00;
    constexpr uint64_t kMagicOffset=0x200;
    if(fileSize<kHeaderSize || offset>static_cast<uint64_t>(INT64_MAX) ||
       fileSize>static_cast<uint64_t>(INT64_MAX)-offset) {
        out.status="NCA menor que o cabeçalho mínimo ou intervalo inválido";
        return false;
    }
    std::array<uint8_t,kHeaderSize> h{};
    stream.clear();
    stream.seekg(static_cast<std::streamoff>(offset),std::ios::beg);
    if(!stream.read(reinterpret_cast<char*>(h.data()),static_cast<std::streamsize>(h.size()))) {
        out.status="Não foi possível ler o cabeçalho NCA";
        return false;
    }
    out.headerPresent=true;
    out.magic.assign(reinterpret_cast<const char*>(h.data()+kMagicOffset),4);
    if(out.magic!="NCA0" && out.magic!="NCA2" && out.magic!="NCA3") {
        out.status="Cabeçalho NCA não reconhecido (pode estar cifrado)";
        return false;
    }
    out.recognized=true;
    out.contentTypeRaw=h[0x205];
    out.contentType=out.contentTypeRaw<=5
        ? static_cast<NcaContentType>(out.contentTypeRaw) : NcaContentType::Unknown;
    out.contentTypeName=ncaContentTypeName(out.contentType);
    out.cryptoType=h[0x206];
    out.keyAreaIndex=h[0x207];
    out.declaredSize=le64(h.data()+0x208);
    out.titleId=le64(h.data()+0x210);
    out.titleIdText=hexBytes(h.data()+0x210,8);
    out.rightsId=hexBytes(h.data()+0x230,16);
    if(out.declaredSize<kHeaderSize || out.declaredSize>fileSize) {
        out.status="Cabeçalho reconhecido, mas tamanho declarado inconsistente";
        out.recognized=false;
        return false;
    }
    constexpr uint64_t kMediaUnit = 0x200;
    for (uint8_t i=0; i<4; ++i) {
        const uint8_t* entry = h.data() + 0x240 + static_cast<size_t>(i)*0x10;
        const uint32_t startUnit = static_cast<uint32_t>(entry[0]) |
            (static_cast<uint32_t>(entry[1])<<8) |
            (static_cast<uint32_t>(entry[2])<<16) |
            (static_cast<uint32_t>(entry[3])<<24);
        const uint32_t endUnit = static_cast<uint32_t>(entry[4]) |
            (static_cast<uint32_t>(entry[5])<<8) |
            (static_cast<uint32_t>(entry[6])<<16) |
            (static_cast<uint32_t>(entry[7])<<24);
        if (startUnit==0 && endUnit==0) continue;
        NcaSectionInfo section;
        section.index=i;
        if (endUnit<=startUnit) {
            section.status="Intervalo de seção inválido";
            out.sections.push_back(section);
            continue;
        }
        const uint64_t startBytes=static_cast<uint64_t>(startUnit)*kMediaUnit;
        const uint64_t endBytes=static_cast<uint64_t>(endUnit)*kMediaUnit;
        if (endBytes>out.declaredSize || endBytes<startBytes) {
            section.status="Seção ultrapassa o tamanho declarado do NCA";
            out.sections.push_back(section);
            continue;
        }
        section.present=true;
        section.offset=startBytes;
        section.size=endBytes-startBytes;
        const uint8_t* fsHeader=h.data()+0x400+static_cast<size_t>(i)*0x200;
        section.fsTypeRaw=fsHeader[0x2];
        section.encryptionTypeRaw=fsHeader[0x3];
        section.fsType=section.fsTypeRaw<=1 ? static_cast<NcaFsType>(section.fsTypeRaw) : NcaFsType::Unknown;
        section.fsTypeName=ncaFsTypeName(section.fsType);
        section.status="Intervalo validado; payload não montado";
        out.sections.push_back(section);
    }
    out.status="Cabeçalho NCA reconhecido; seções identificadas, payload ainda não montado";
    return true;
}
