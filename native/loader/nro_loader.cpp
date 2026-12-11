#include "nro_loader.h"
#include "memory.h"
#include <algorithm>
#include <limits>
namespace {
uint32_t rd32(const std::vector<uint8_t>& b,size_t o){return uint32_t(b[o])|(uint32_t(b[o+1])<<8)|(uint32_t(b[o+2])<<16)|(uint32_t(b[o+3])<<24);}
bool inside(uint32_t o,uint32_t n,size_t total){return o<=total && n<=total-o;}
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
 if(out)*out=h;return true;
}
