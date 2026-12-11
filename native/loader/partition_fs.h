#pragma once
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

struct PartitionFsEntry {
    std::string name;
    uint64_t offset = 0; // absolute offset in the source stream
    uint64_t size = 0;
};

struct PartitionFsInfo {
    bool valid = false;
    uint64_t regionOffset = 0;
    uint64_t regionSize = 0;
    uint32_t entryCount = 0;
    std::vector<PartitionFsEntry> entries;
    std::string status;
};

// Parses a plaintext PFS0/PartitionFS region without reading outside its bounds.
// This routine does not decrypt NCA data.
bool readPartitionFs(std::istream& stream, uint64_t regionOffset,
                     uint64_t regionSize, PartitionFsInfo& out);
