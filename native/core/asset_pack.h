#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

struct AAssetManager;

struct AssetPackInfo {
    std::string path;
    bool exists = false;
    uint64_t sizeBytes = 0;
    uint32_t magicValid = 0;
    std::string summary;
};

AssetPackInfo inspectAssetPack(const std::string& path);
AssetPackInfo inspectApkAsset(AAssetManager* mgr, const char* assetName);
