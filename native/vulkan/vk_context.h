#pragma once
#include <cstdint>
#include <string>

class GpuState;

struct VkContext {
    bool vulkanAvailable = false;
    bool hasGraphicsQueue = false;
    bool surfaceReady = false;
    uint32_t graphicsQueueFamilyIndex = 0U;
    std::string deviceName = "Android Vulkan / Probe Pending";
    std::string apiVersion = "1.1";
    std::string status = "Init pending";
    int viewportWidth = 1280;
    int viewportHeight = 720;
    int boundShader = 0;
    uint64_t frameCount = 0ULL;
    uint64_t drawCalls = 0ULL;
    uint64_t clearCalls = 0ULL;

    void* vkLib_ = nullptr;
    void* instance_ = nullptr;
    void* physicalDevice_ = nullptr;
    void* device_ = nullptr;
    void* graphicsQueue_ = nullptr;
    void* surface_ = nullptr;
    void* nativeWindow_ = nullptr;
    void* androidLib_ = nullptr;

    VkContext();
    ~VkContext();
    bool initializeMinimalTest();
    void probeVulkan();
    void attachAndroidSurface(void* nativeWindow);
    void detachAndroidSurface();
    void syncFromGpuState(const GpuState& gpu);
    std::string summary() const;
};
