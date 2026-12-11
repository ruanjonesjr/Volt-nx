#include "nro_loader.h"
#include "memory.h"
#include <algorithm>
#include <limits>
namespace {
uint32_t rd32(const std::vector<uint8_t>& b,size_t o){return uint32_t(b[o])|(uint32_t(b[o+1])<<8)|(uint32_t(b[o+2])<<16)|(uint32_t(b[o+3])<<24);}
bool inside(uint32_t o,uint32_t n,size_t total){return o<=total && n<=total-o;}
}
namespace {
uint64_t rd64(const Memory& mem, uint64_t addr, bool& ok) {
    uint8_t bytes[8]{};
    ok = mem.readBytes(addr, bytes, sizeof(bytes)) == sizeof(bytes);
    uint64_t value = 0;
    if (ok) for (size_t i = 0; i < 8; ++i) value |= uint64_t(bytes[i]) << (i * 8U);
    return value;
}
bool wr64(Memory& mem, uint64_t addr, uint64_t value) {
    uint8_t bytes[8];
    for (size_t i = 0; i < 8; ++i) bytes[i] = static_cast<uint8_t>(value >> (i * 8U));
    return mem.writeBytes(addr, bytes, sizeof(bytes)) == sizeof(bytes);
}
bool addSignedOffset(uint64_t base, int32_t offset, uint64_t& out) {
    if (offset >= 0) {
        const uint64_t amount = static_cast<uint32_t>(offset);
        if (base > UINT64_MAX - amount) return false;
        out = base + amount;
    } else {
        const uint64_t amount = uint64_t(-int64_t(offset));
        if (base < amount) return false;
        out = base - amount;
    }
    return true;
}
bool applyNroRela(uint64_t imageBase, uint32_t imageSize, Memory& mem) {
    if (imageSize < 8U || !mem.inBounds(imageBase, imageSize)) return false;
    bool ok = false;
    uint8_t start[8]{};
    if (mem.readBytes(imageBase, start, sizeof(start)) != sizeof(start)) return false;
    const uint32_t modOffset = uint32_t(start[4]) | (uint32_t(start[5]) << 8) |
        (uint32_t(start[6]) << 16) | (uint32_t(start[7]) << 24);
    if (modOffset == 0U || modOffset > imageSize || imageSize - modOffset < 0x1CU) return true;
    const uint64_t mod = imageBase + modOffset;
    uint8_t modHeader[0x1C]{};
    if (mem.readBytes(mod, modHeader, sizeof(modHeader)) != sizeof(modHeader)) return false;
    if (modHeader[0] != 'M' || modHeader[1] != 'O' || modHeader[2] != 'D' || modHeader[3] != '0') return true;
    auto s32at = [&](size_t p) {
        uint32_t v = uint32_t(modHeader[p]) | (uint32_t(modHeader[p+1]) << 8) |
            (uint32_t(modHeader[p+2]) << 16) | (uint32_t(modHeader[p+3]) << 24);
        return static_cast<int32_t>(v);
    };
    uint64_t dyn = 0;
    if (!addSignedOffset(mod, s32at(4), dyn) || dyn < imageBase || dyn - imageBase >= imageSize) return false;
    const uint64_t imageEnd = imageBase + imageSize;
    uint64_t relaPtr = 0, relaSize = 0, relaEnt = 24;
    bool hasRela = false, hasRelaSize = false;
    bool terminated = false;
    for (uint64_t p = dyn, count = 0; count < imageSize / 16U; ++count, p += 16U) {
        if (p > imageEnd || imageEnd - p < 16U) return false;
        uint8_t entry[16]{};
        if (mem.readBytes(p, entry, sizeof(entry)) != sizeof(entry)) return false;
        uint64_t tag = 0, value = 0;
        for (size_t i = 0; i < 8; ++i) { tag |= uint64_t(entry[i]) << (i*8U); value |= uint64_t(entry[8+i]) << (i*8U); }
        if (tag == 0U) { terminated = true; break; }
        if (tag == 7U) { relaPtr = value; hasRela = true; }
        else if (tag == 8U) { relaSize = value; hasRelaSize = true; }
        else if (tag == 9U) { relaEnt = value; }
    }
    if (!terminated) return false;
    if (!hasRela && !hasRelaSize) return true;
    if (!hasRela || !hasRelaSize || relaEnt != 24U || relaSize % relaEnt != 0U) return false;
    if (relaPtr > imageSize || relaSize > imageSize - relaPtr) return false;
    const uint64_t count = relaSize / relaEnt;
    struct Patch { uint64_t target; uint64_t value; };
    std::vector<Patch> patches;
    patches.reserve(static_cast<size_t>(count));
    for (uint64_t i = 0; i < count; ++i) {
        const uint64_t entryAddr = imageBase + relaPtr + i * relaEnt;
        uint8_t entry[24]{};
        if (mem.readBytes(entryAddr, entry, sizeof(entry)) != sizeof(entry)) return false;
        auto get64 = [&](size_t p) { uint64_t v=0; for(size_t j=0;j<8;++j)v|=uint64_t(entry[p+j])<<(j*8U); return v; };
        const uint64_t offset = get64(0), info = get64(8);
        const int64_t addend = static_cast<int64_t>(get64(16));
        const uint32_t type = static_cast<uint32_t>(info & 0xFFFFFFFFULL);
        if (type == 0U) continue; // R_AARCH64_NONE
        if (type != 1027U) return false; // R_AARCH64_RELATIVE
        if (offset > imageSize || imageSize - offset < 8U) return false;
        uint64_t value = 0;
        if (addend >= 0) {
            if (imageBase > UINT64_MAX - static_cast<uint64_t>(addend)) return false;
            value = imageBase + static_cast<uint64_t>(addend);
        } else {
            const uint64_t magnitude = uint64_t(-(addend + 1)) + 1U;
            if (imageBase < magnitude) return false;
            value = imageBase - magnitude;
        }
        const uint64_t target = imageBase + offset;
        if (!mem.inBounds(target, 8U)) return false;
        patches.push_back({target, value});
    }
    for (const Patch& patch : patches) if (!wr64(mem, patch.target, patch.value)) return false;
    (void)ok;
    return true;
}

bool NroLoader::parseHeader(const std::vector<uint8_t>& b,NroHeaderInfo& out){
 if(b.size()<0x48 || b[0x10]!='N'||b[0x11]!='R'||b[0x12]!='O'||b[0x13]!='0') return false;
 NroHeaderInfo h; h.imageSize=rd32(b,0x18); h.textOffset=rd32(b,0x20); h.textSize=rd32(b,0x24);
 h.roOffset=rd32(b,0x28); h.roSize=rd32(b,0x2c); h.dataOffset=rd32(b,0x30); h.dataSize=rd32(b,0x34); h.bssSize=rd32(b,0x38);
 if(h.imageSize<0x48||h.imageSize>b.size()||!h.textSize||!inside(h.textOffset,h.textSize,h.imageSize)||!inside(h.roOffset,h.roSize,h.imageSize)||!inside(h.dataOffset,h.dataSize,h.imageSize)) return false;
 const uint64_t a0=h.textOffset,a1=a0+h.textSize,b0=h.roOffset,b1=b0+h.roSize,c0=h.dataOffset,c1=c0+h.dataSize;
 if((h.roSize&&a0<b1&&b0<a1)||(h.dataSize&&a0<c1&&c0<a1)||(h.roSize&&h.dataSize&&b0<c1&&c0<b1)) return false;
 out=h; return true;
}
bool NroLoader::mapIntoMemory(const std::vector<uint8_t>& b,uint64_t base,Memory& mem,NroHeaderInfo* out){
 NroHeaderInfo h; if(!parseHeader(b,h)) return false;
 const uint64_t textEnd=uint64_t(h.textOffset)+h.textSize;
 const uint64_t roEnd=uint64_t(h.roOffset)+h.roSize;
 const uint64_t dataEnd=uint64_t(h.dataOffset)+h.dataSize;
 const uint64_t bssEnd=dataEnd+h.bssSize;
 const uint64_t end=std::max(textEnd,std::max(roEnd,bssEnd));
 if(h.bssSize && ((uint64_t(h.textOffset)<bssEnd && dataEnd<textEnd) ||
                  (h.roSize && uint64_t(h.roOffset)<bssEnd && dataEnd<roEnd))) return false;
 if(end>SIZE_MAX||base>UINT64_MAX-end||!mem.inBounds(base,static_cast<size_t>(end))) return false;
 struct S{uint32_t off,size;const char* label;bool exec;};
 const S segs[]={{h.textOffset,h.textSize,"nro_text",true},{h.roOffset,h.roSize,"nro_ro",false},{h.dataOffset,h.dataSize,"nro_data",false}};
 // Validate the complete image against existing mappings before writing any bytes.
 for(const auto& s:segs) {
   if(s.size && !mem.isRegionAvailable(base+s.off,s.size)) return false;
 }
 if(h.bssSize && !mem.isRegionAvailable(base+dataEnd,static_cast<size_t>(h.bssSize))) return false;
 for(size_t i=0;i<3;i++) for(size_t j=i+1;j<3;j++) {
   if(!segs[i].size||!segs[j].size) continue;
   const uint64_t a=base+segs[i].off, b0=base+segs[j].off;
   if(a < b0+segs[j].size && b0 < a+segs[i].size) return false;
 }
 for(const auto& s:segs) if(s.size && mem.writeBytes(base+s.off,b.data()+s.off,s.size)!=s.size) return false;
 if(h.bssSize){std::vector<uint8_t> z(4096,0);uint64_t p=base+h.dataOffset+h.dataSize,left=h.bssSize;while(left){size_t n=static_cast<size_t>(std::min<uint64_t>(left,z.size()));if(mem.writeBytes(p,z.data(),n)!=n)return false;p+=n;left-=n;}}
 for(const auto& s:segs) if(s.size) mem.mapRegion(base+s.off,s.size,s.label,s.exec);
 if(h.bssSize)mem.mapRegion(base+h.dataOffset+h.dataSize,h.bssSize,"nro_bss",false);
 if(!applyNroRela(base, static_cast<uint32_t>(end), mem)) return false;
 if(out)*out=h;return true;
}
