#pragma once
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

struct RomFsFile {
    std::string name;
    uint64_t offset = 0; // absolute source-stream offset
    uint64_t size = 0;
};
struct RomFsInfo {
    bool valid = false;
    uint64_t regionOffset = 0;
    uint64_t regionSize = 0;
    uint64_t fileDataOffset = 0;
    std::vector<RomFsFile> files;
    std::string status;
};

// Reads a plaintext RomFS filesystem layer. The enclosing IVFC verification
// and NCA decryption are deliberately separate stages.
bool readRomFs(std::istream& stream, uint64_t regionOffset,
               uint64_t regionSize, RomFsInfo& out);
