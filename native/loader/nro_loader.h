#pragma once
#include <cstdint>
#include <vector>
class Memory;
struct NroHeaderInfo { uint32_t textOffset=0,textSize=0,roOffset=0,roSize=0,dataOffset=0,dataSize=0,bssSize=0,imageSize=0; };
class NroLoader {
public:
 static bool parseHeader(const std::vector<uint8_t>& bytes,NroHeaderInfo& out);
 static bool mapIntoMemory(const std::vector<uint8_t>& bytes,uint64_t baseAddr,Memory& mem,NroHeaderInfo* outInfo=nullptr);
};
