#include "vfs_archive.h"

bool VfsArchive::addFile(const std::string& virtualPath, const std::vector<uint8_t>& data) {
    if (virtualPath.empty()) return false;
    files_[virtualPath] = data;
    return true;
}

bool VfsArchive::exists(const std::string& virtualPath) const {
    return files_.find(virtualPath) != files_.end();
}

bool VfsArchive::readFile(const std::string& virtualPath, std::vector<uint8_t>& out) const {
    auto it = files_.find(virtualPath);
    if (it == files_.end()) return false;
    out = it->second;
    return true;
}

bool VfsArchive::removeFile(const std::string& virtualPath) {
    return files_.erase(virtualPath) > 0;
}

size_t VfsArchive::fileCount() const {
    return files_.size();
}
