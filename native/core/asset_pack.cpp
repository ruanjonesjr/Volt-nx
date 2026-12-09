#include "asset_pack.h"
#include "logger.h"
#include <cstring>
#include <fstream>
#include <sstream>

#if defined(__ANDROID__) && defined(VOLT_NX_USE_ANDROID_LOG)
#include <android/asset_manager.h>
#endif

AssetPackInfo inspectAssetPack(const std::string& path) {
    AssetPackInfo info;
    info.path = path;

    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f.is_open()) {
        info.summary = "Pacote de assets nao encontrado";
        return info;
    }

    std::streamsize sz = f.tellg();
    if (sz < 0) {
        info.summary = "Erro ao ler tamanho do pacote";
        return info;
    }

    info.exists = true;
    info.sizeBytes = static_cast<uint64_t>(sz);

    f.seekg(0, std::ios::beg);
    char hdr[8]{};
    if (info.sizeBytes >= 8 && f.read(hdr, 8)) {
        if (std::memcmp(hdr, "VNXPACK1", 8) == 0) {
            info.magicValid = 1;
        }
    }

    std::ostringstream oss;
    oss << (info.sizeBytes / (1024ULL * 1024ULL)) << " MB (" << info.sizeBytes << " B)"
        << " | header=" << (info.magicValid ? "VNXPACK1" : "RAW");
    info.summary = oss.str();
    return info;
}

AssetPackInfo inspectApkAsset(AAssetManager* mgr, const char* assetName) {
    AssetPackInfo info;
    info.path = assetName ? assetName : "";

#if defined(__ANDROID__) && defined(VOLT_NX_USE_ANDROID_LOG)
    if (!mgr || !assetName || assetName[0] == '\0') {
        info.summary = "AAssetManager indisponivel";
        return info;
    }

    AAsset* asset = AAssetManager_open(mgr, assetName, AASSET_MODE_BUFFER);
    if (!asset) {
        info.summary = "Asset ausente dentro do APK";
        return info;
    }

    off64_t len = AAsset_getLength64(asset);
    info.exists = true;
    info.sizeBytes = len > 0 ? static_cast<uint64_t>(len) : 0ULL;

    char hdr[8]{};
    if (info.sizeBytes >= 8) {
        int rd = AAsset_read(asset, hdr, 8);
        if (rd == 8 && std::memcmp(hdr, "VNXPACK1", 8) == 0) {
            info.magicValid = 1;
        }
    }
    AAsset_close(asset);

    std::ostringstream oss;
    oss << (info.sizeBytes / (1024ULL * 1024ULL)) << " MB (" << info.sizeBytes << " B)"
        << " | header=" << (info.magicValid ? "VNXPACK1" : "RAW");
    info.summary = oss.str();
#else
    (void)mgr;
    info.summary = "Modo desktop/Termux (sem AAssetManager)";
#endif

    return info;
}
