#pragma once
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

enum class NcaContentType : uint8_t {
    Program = 0,
    Meta = 1,
    Control = 2,
    Manual = 3,
    Data = 4,
    PublicData = 5,
    Unknown = 255
};

enum class NcaFsType : uint8_t { RomFs = 0, PartitionFs = 1, Unknown = 255 };
struct NcaSectionInfo {
    uint8_t index = 0;
    bool present = false;
    uint64_t offset = 0;
    uint64_t size = 0;
    uint8_t fsTypeRaw = 255;
    uint8_t encryptionTypeRaw = 255;
    NcaFsType fsType = NcaFsType::Unknown;
    std::string fsTypeName;
    std::string status;
    bool filesystemParsed = false;
    uint32_t filesystemEntryCount = 0;
};

struct NcaInfo {
    bool headerPresent = false;
    bool recognized = false;
    uint64_t fileOffset = 0;
    uint64_t fileSize = 0;
    uint64_t declaredSize = 0;
    uint64_t titleId = 0;
    uint8_t contentTypeRaw = 255;
    NcaContentType contentType = NcaContentType::Unknown;
    uint8_t cryptoType = 0;
    uint8_t keyAreaIndex = 0;
    std::string magic;
    std::string titleIdText;
    std::string rightsId;
    std::string contentTypeName;
    std::string status;
    std::vector<NcaSectionInfo> sections;
};

// Reads and validates the public NCA header structure only.
// It does not decrypt content or bypass Nintendo's access controls.
bool readNcaHeader(std::istream& stream, uint64_t offset, uint64_t fileSize, NcaInfo& out);
std::string ncaContentTypeName(NcaContentType type);
std::string ncaFsTypeName(NcaFsType type);
