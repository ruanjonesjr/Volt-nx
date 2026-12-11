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
    out.status="Cabeçalho NCA reconhecido; conteúdo ainda não descriptografado";
    return true;
}
