#pragma once
#include <android/native_window.h>
#include <cstdint>
#include <string>
#include <vector>

// Android platform declarations must be enabled before including Vulkan headers.
#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

class AndroidVulkanPresenter {
public:
    AndroidVulkanPresenter() = default;
    ~AndroidVulkanPresenter();
    AndroidVulkanPresenter(const AndroidVulkanPresenter&) = delete;
    AndroidVulkanPresenter& operator=(const AndroidVulkanPresenter&) = delete;

    bool attach(ANativeWindow* window, uint32_t width, uint32_t height);
    void detach();
    bool resize(uint32_t width, uint32_t height);
    bool renderFrame(uint32_t clearColorRgba);
    const std::string& status() const { return status_; }
    const std::string& gpuName() const { return gpuName_; }
    uint64_t presentedFrames() const { return presentedFrames_; }

private:
    bool createInstanceAndSurface();
    bool selectDeviceAndQueue();
    bool createSwapchain();
    bool createRenderResources();
    bool recreateSwapchain();
    bool recordClearCommand(uint32_t imageIndex, uint32_t clearColorRgba);
    void destroySwapchainResources();
    void setError(const char* operation, VkResult result);

    ANativeWindow* window_ = nullptr;
    uint32_t width_ = 0, height_ = 0;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = UINT32_MAX;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat colorFormat_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{};
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> commandBuffers_;
    VkSemaphore imageAvailable_ = VK_NULL_HANDLE;
    VkSemaphore renderFinished_ = VK_NULL_HANDLE;
    VkFence frameFence_ = VK_NULL_HANDLE;

    PFN_vkCreateAndroidSurfaceKHR createAndroidSurface_ = nullptr;
    PFN_vkDestroySurfaceKHR destroySurface_ = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR getSurfaceSupport_ = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR getSurfaceCapabilities_ = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR getSurfaceFormats_ = nullptr;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR getPresentModes_ = nullptr;
    PFN_vkCreateSwapchainKHR createSwapchain_ = nullptr;
    PFN_vkDestroySwapchainKHR destroySwapchain_ = nullptr;
    PFN_vkGetSwapchainImagesKHR getSwapchainImages_ = nullptr;
    PFN_vkAcquireNextImageKHR acquireNextImage_ = nullptr;
    PFN_vkQueuePresentKHR queuePresent_ = nullptr;

    std::string status_ = "Vulkan presenter parado";
    std::string gpuName_ = "GPU não selecionada";
    uint64_t presentedFrames_ = 0;
};
