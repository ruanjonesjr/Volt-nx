#include "vk_context.h"
#include "../gpu/gpu_state.h"
#include "logger.h"
#include <dlfcn.h>
#include <sstream>
#include <vector>

namespace {
constexpr uint32_t VK_API_VERSION_1_0_VAL = (1U << 22);
constexpr uint32_t VK_SUCCESS_VAL = 0U;
constexpr uint32_t VK_QUEUE_GRAPHICS_BIT_VAL = 0x00000001U;

constexpr uint32_t VK_STRUCTURE_TYPE_APPLICATION_INFO_VAL = 0U;
constexpr uint32_t VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO_VAL = 1U;
constexpr uint32_t VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO_VAL = 2U;
constexpr uint32_t VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO_VAL = 3U;
constexpr uint32_t VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR_VAL = 1000008000U;

struct VkApplicationInfoC {
    uint32_t sType;
    const void* pNext;
    const char* pApplicationName;
    uint32_t applicationVersion;
    const char* pEngineName;
    uint32_t engineVersion;
    uint32_t apiVersion;
};

struct VkInstanceCreateInfoC {
    uint32_t sType;
    const void* pNext;
    uint32_t flags;
    const VkApplicationInfoC* pApplicationInfo;
    uint32_t enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    uint32_t enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
};

struct VkPhysicalDevicePropertiesC {
    uint32_t apiVersion;
    uint32_t driverVersion;
    uint32_t vendorID;
    uint32_t deviceID;
    uint32_t deviceType;
    char deviceName[256];
    uint8_t pipelineCacheUUID[16];
};

struct VkQueueFamilyPropertiesC {
    uint32_t queueFlags;
    uint32_t queueCount;
    uint32_t timestampValidBits;
    uint32_t minImageTransferGranularityWidth;
    uint32_t minImageTransferGranularityHeight;
    uint32_t minImageTransferGranularityDepth;
};

struct VkDeviceQueueCreateInfoC {
    uint32_t sType;
    const void* pNext;
    uint32_t flags;
    uint32_t queueFamilyIndex;
    uint32_t queueCount;
    const float* pQueuePriorities;
};

struct VkDeviceCreateInfoC {
    uint32_t sType;
    const void* pNext;
    uint32_t flags;
    uint32_t queueCreateInfoCount;
    const VkDeviceQueueCreateInfoC* pQueueCreateInfos;
    uint32_t enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    uint32_t enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
    const void* pEnabledFeatures;
};

struct VkAndroidSurfaceCreateInfoKHRC {
    uint32_t sType;
    const void* pNext;
    uint32_t flags;
    void* window;
};

using PFN_vkCreateInstance = uint32_t (*)(const VkInstanceCreateInfoC*, const void*, void**);
using PFN_vkDestroyInstance = void (*)(void*, const void*);
using PFN_vkEnumeratePhysicalDevices = uint32_t (*)(void*, uint32_t*, void**);
using PFN_vkGetPhysicalDeviceProperties = void (*)(void*, VkPhysicalDevicePropertiesC*);
using PFN_vkGetPhysicalDeviceQueueFamilyProperties = void (*)(void*, uint32_t*, VkQueueFamilyPropertiesC*);
using PFN_vkCreateDevice = uint32_t (*)(void*, const VkDeviceCreateInfoC*, const void*, void**);
using PFN_vkDestroyDevice = void (*)(void*, const void*);
using PFN_vkGetDeviceQueue = void (*)(void*, uint32_t, uint32_t, void**);
using PFN_vkCreateAndroidSurfaceKHR = uint32_t (*)(void*, const VkAndroidSurfaceCreateInfoKHRC*, const void*, void**);
using PFN_vkDestroySurfaceKHR = void (*)(void*, void*, const void*);

using PFN_ANativeWindow_release = void (*)(void* window);
} // namespace

VkContext::VkContext() {
    probeVulkan();
    logInfo("VULKAN", deviceName + " | api=" + apiVersion + " | " + status);
}

VkContext::~VkContext() {
    detachAndroidSurface();

    if (vkLib_) {
        if (device_) {
            auto destroyDev = reinterpret_cast<PFN_vkDestroyDevice>(dlsym(vkLib_, "vkDestroyDevice"));
            if (destroyDev) destroyDev(device_, nullptr);
            device_ = nullptr;
        }
        if (instance_) {
            auto destroyInst = reinterpret_cast<PFN_vkDestroyInstance>(dlsym(vkLib_, "vkDestroyInstance"));
            if (destroyInst) destroyInst(instance_, nullptr);
            instance_ = nullptr;
        }
        dlclose(vkLib_);
        vkLib_ = nullptr;
    }

    if (androidLib_) {
        dlclose(androidLib_);
        androidLib_ = nullptr;
    }
}

void VkContext::probeVulkan() {
    vulkanAvailable = false;
    hasGraphicsQueue = false;

    vkLib_ = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!vkLib_) {
        deviceName = "Vulkan Fallback (libvulkan.so unavailable)";
        status = "fallback";
        return;
    }

    auto vkCreateInstanceFn = reinterpret_cast<PFN_vkCreateInstance>(dlsym(vkLib_, "vkCreateInstance"));
    auto vkEnumDevsFn = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(dlsym(vkLib_, "vkEnumeratePhysicalDevices"));
    auto vkGetPropsFn = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(dlsym(vkLib_, "vkGetPhysicalDeviceProperties"));
    auto vkGetQueuePropsFn = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
        dlsym(vkLib_, "vkGetPhysicalDeviceQueueFamilyProperties"));
    auto vkCreateDeviceFn = reinterpret_cast<PFN_vkCreateDevice>(dlsym(vkLib_, "vkCreateDevice"));
    auto vkGetDeviceQueueFn = reinterpret_cast<PFN_vkGetDeviceQueue>(dlsym(vkLib_, "vkGetDeviceQueue"));

    if (!vkCreateInstanceFn || !vkEnumDevsFn || !vkGetPropsFn ||
        !vkGetQueuePropsFn || !vkCreateDeviceFn || !vkGetDeviceQueueFn) {
        deviceName = "Vulkan Fallback (queue/device symbols missing)";
        status = "fallback";
        return;
    }

    const char* exts[] = {
        "VK_KHR_surface",
        "VK_KHR_android_surface"
    };

    VkApplicationInfoC appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO_VAL;
    appInfo.pApplicationName = "VOLT-NX";
    appInfo.applicationVersion = 1U;
    appInfo.pEngineName = "VOLT-NX-Engine";
    appInfo.engineVersion = 1U;
    appInfo.apiVersion = VK_API_VERSION_1_0_VAL;

    VkInstanceCreateInfoC createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO_VAL;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = 2U;
    createInfo.ppEnabledExtensionNames = exts;

    if (vkCreateInstanceFn(&createInfo, nullptr, &instance_) != VK_SUCCESS_VAL || !instance_) {
        createInfo.enabledExtensionCount = 0U;
        createInfo.ppEnabledExtensionNames = nullptr;
        if (vkCreateInstanceFn(&createInfo, nullptr, &instance_) != VK_SUCCESS_VAL || !instance_) {
            deviceName = "Vulkan Fallback (vkCreateInstance failed)";
            status = "fallback";
            return;
        }
    }

    uint32_t gpuCount = 0U;
    if (vkEnumDevsFn(instance_, &gpuCount, nullptr) == VK_SUCCESS_VAL && gpuCount > 0U) {
        uint32_t one = 1U;
        if (vkEnumDevsFn(instance_, &one, &physicalDevice_) == VK_SUCCESS_VAL && physicalDevice_) {
            VkPhysicalDevicePropertiesC props{};
            vkGetPropsFn(physicalDevice_, &props);
            if (props.deviceName[0] != '\0') {
                deviceName = props.deviceName;
            }
            uint32_t major = (props.apiVersion >> 22) & 0x7FU;
            uint32_t minor = (props.apiVersion >> 12) & 0x3FFU;
            uint32_t patch = props.apiVersion & 0xFFFU;
            std::ostringstream ver;
            ver << major << "." << minor << "." << patch;
            apiVersion = ver.str();
            vulkanAvailable = true;
        }
    }

    if (!vulkanAvailable || !physicalDevice_) {
        deviceName = "Vulkan Fallback (no physical GPU)";
        status = "fallback";
        return;
    }

    uint32_t qCount = 0U;
    vkGetQueuePropsFn(physicalDevice_, &qCount, nullptr);
    std::vector<VkQueueFamilyPropertiesC> qProps(qCount);
    if (qCount > 0U) {
        vkGetQueuePropsFn(physicalDevice_, &qCount, qProps.data());
        for (uint32_t i = 0; i < qCount; ++i) {
            if ((qProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT_VAL) != 0U && qProps[i].queueCount > 0U) {
                graphicsQueueFamilyIndex = i;
                hasGraphicsQueue = true;
                break;
            }
        }
    }

    if (hasGraphicsQueue) {
        const float priority = 1.0f;
        VkDeviceQueueCreateInfoC qCreate{};
        qCreate.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO_VAL;
        qCreate.queueFamilyIndex = graphicsQueueFamilyIndex;
        qCreate.queueCount = 1U;
        qCreate.pQueuePriorities = &priority;

        VkDeviceCreateInfoC devCreate{};
        devCreate.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO_VAL;
        devCreate.queueCreateInfoCount = 1U;
        devCreate.pQueueCreateInfos = &qCreate;

        if (vkCreateDeviceFn(physicalDevice_, &devCreate, nullptr, &device_) == VK_SUCCESS_VAL && device_) {
            vkGetDeviceQueueFn(device_, graphicsQueueFamilyIndex, 0U, &graphicsQueue_);
        }
    }

    status = (graphicsQueue_ != nullptr) ? "ready_q" : "ready_no_q";
}

void VkContext::attachAndroidSurface(void* nativeWindow) {
    detachAndroidSurface();
    nativeWindow_ = nativeWindow;
    if (!nativeWindow_) {
        surfaceReady = false;
        return;
    }

    if (vulkanAvailable && instance_ && vkLib_) {
        auto createSurfaceFn = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(
            dlsym(vkLib_, "vkCreateAndroidSurfaceKHR"));
        if (createSurfaceFn) {
            VkAndroidSurfaceCreateInfoKHRC surfInfo{};
            surfInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR_VAL;
            surfInfo.window = nativeWindow_;
            if (createSurfaceFn(instance_, &surfInfo, nullptr, &surface_) == VK_SUCCESS_VAL && surface_) {
                surfaceReady = true;
                logInfo("VULKAN", "VkSurfaceKHR criada para ANativeWindow");
                return;
            }
        }
    }

    surfaceReady = true;
    logInfo("VULKAN", "ANativeWindow anexado em modo fallback/sem extensao");
}

void VkContext::detachAndroidSurface() {
    if (surface_ && instance_ && vkLib_) {
        auto destroySurfaceFn = reinterpret_cast<PFN_vkDestroySurfaceKHR>(
            dlsym(vkLib_, "vkDestroySurfaceKHR"));
        if (destroySurfaceFn) {
            destroySurfaceFn(instance_, surface_, nullptr);
        }
    }
    surface_ = nullptr;
    surfaceReady = false;

    if (nativeWindow_) {
        if (!androidLib_) {
            androidLib_ = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        }
        if (androidLib_) {
            auto releaseWin = reinterpret_cast<PFN_ANativeWindow_release>(
                dlsym(androidLib_, "ANativeWindow_release"));
            if (releaseWin) {
                releaseWin(nativeWindow_);
            }
        }
        nativeWindow_ = nullptr;
    }
}

void VkContext::syncFromGpuState(const GpuState& gpu) {
    viewportWidth = gpu.viewportWidth();
    viewportHeight = gpu.viewportHeight();
    boundShader = gpu.boundShader();
    frameCount = gpu.frameCount();
    drawCalls = gpu.drawCalls();
    clearCalls = gpu.clearCalls();

    std::ostringstream oss;
    oss << (vulkanAvailable ? "vk_ok" : "fallback")
        << (graphicsQueue_ ? "+q" : "")
        << (surfaceReady ? "+surf" : "")
        << " " << viewportWidth << "x" << viewportHeight
        << " shader=" << boundShader
        << " frames=" << frameCount
        << " draws=" << drawCalls
        << " clears=" << clearCalls;
    status = oss.str();
}

std::string VkContext::summary() const {
    std::ostringstream oss;
    oss << "VK[" << (vulkanAvailable ? "OK" : "FALLBACK")
        << " qFam=" << graphicsQueueFamilyIndex
        << " q=" << (graphicsQueue_ ? "1" : "0")
        << " surf=" << (surfaceReady ? "1" : "0")
        << " dev=" << deviceName
        << " api=" << apiVersion
        << " st=" << status << "]";
    return oss.str();
}
