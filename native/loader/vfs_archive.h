#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class VfsArchive {
public:
    bool addFile(const std::string& virtualPath, const std::vector<uint8_t>& data);
    bool exists(const std::string& virtualPath) const;
    bool readFile(const std::string& virtualPath, std::vector<uint8_t>& out) const;
    bool removeFile(const std::string& virtualPath);
    size_t fileCount() const;

private:
    std::unordered_map<std::string, std::vector<uint8_t>> files_;
};
