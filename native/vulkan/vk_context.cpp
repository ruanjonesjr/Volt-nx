#include "vk_context.h"
#include "gpu_state.h"
#include <android/log.h>
#include <dlfcn.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <vector>

#define VK_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VOLT_VK", __VA_ARGS__)
#define VK_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "VOLT_VK", __VA_ARGS__)

namespace {
struct VulkanApi {
    PFN_vkEnumerateInstanceExtensionProperties vkEnumerateInstanceExtensionProperties = nullptr;
    PFN_vkCreateInstance vkCreateInstance = nullptr;
    PFN_vkDestroyInstance vkDestroyInstance = nullptr;
    PFN_vkEnumeratePhysicalDevices vkEnumeratePhysicalDevices = nullptr;
    PFN_vkGetPhysicalDeviceProperties vkGetPhysicalDeviceProperties = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties vkGetPhysicalDeviceQueueFamilyProperties = nullptr;
    PFN_vkCreateDevice vkCreateDevice = nullptr;
    PFN_vkDestroyDevice vkDestroyDevice = nullptr;
    PFN_vkGetDeviceQueue vkGetDeviceQueue = nullptr;
};

template <typename Fn>
bool loadSym(void* lib, const char* name, Fn& outFn) {
    outFn = reinterpret_cast<Fn>(dlsym(lib, name));
    if (!outFn) {
        VK_LOGE("Falha no dlsym(%s): %s", name, dlerror());
        return false;
    }
    return true;
}

bool loadVulkanApi(void* lib, VulkanApi& api) {
    return loadSym(lib, "vkEnumerateInstanceExtensionProperties", api.vkEnumerateInstanceExtensionProperties) &&
           loadSym(lib, "vkCreateInstance", api.vkCreateInstance) &&
           loadSym(lib, "vkDestroyInstance", api.vkDestroyInstance) &&
           loadSym(lib, "vkEnumeratePhysicalDevices", api.vkEnumeratePhysicalDevices) &&
           loadSym(lib, "vkGetPhysicalDeviceProperties", api.vkGetPhysicalDeviceProperties) &&
           loadSym(lib, "vkGetPhysicalDeviceQueueFamilyProperties", api.vkGetPhysicalDeviceQueueFamilyProperties) &&
           loadSym(lib, "vkCreateDevice", api.vkCreateDevice) &&
           loadSym(lib, "vkDestroyDevice", api.vkDestroyDevice) &&
           loadSym(lib, "vkGetDeviceQueue", api.vkGetDeviceQueue);
}

bool hasInstanceExtension(const VulkanApi& api, const char* name) {
    if (!api.vkEnumerateInstanceExtensionProperties) return false;
    uint32_t count = 0;
    if (api.vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr) != VK_SUCCESS || count == 0) {
        return false;
    }
    std::vector<VkExtensionProperties> exts(count);
    if (api.vkEnumerateInstanceExtensionProperties(nullptr, &count, exts.data()) != VK_SUCCESS) {
        return false;
    }
    for (const auto& ext : exts) {
        if (std::strcmp(ext.extensionName, name) == 0) {
            return true;
        }
    }
    return false;
}

std::string formatApiVersion(uint32_t ver) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%u.%u.%u",
                  VK_API_VERSION_MAJOR(ver),
                  VK_API_VERSION_MINOR(ver),
                  VK_API_VERSION_PATCH(ver));
    return std::string(buf);
}
} // namespace

VkContext::VkContext() = default;

VkContext::~VkContext() {
    detachAndroidSurface();
    if (device_ != nullptr && vkLib_ != nullptr) {
        auto fnDestroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(dlsym(vkLib_, "vkDestroyDevice"));
        if (fnDestroyDevice) fnDestroyDevice(static_cast<VkDevice>(device_), nullptr);
        device_ = nullptr;
    }
    if (instance_ != nullptr && vkLib_ != nullptr) {
        auto fnDestroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(dlsym(vkLib_, "vkDestroyInstance"));
        if (fnDestroyInstance) fnDestroyInstance(static_cast<VkInstance>(instance_), nullptr);
        instance_ = nullptr;
    }
    if (vkLib_ != nullptr) {
        dlclose(vkLib_);
        vkLib_ = nullptr;
    }
}

bool VkContext::initializeMinimalTest() {
    VK_LOGI("Passo 1: carregando libvulkan.so...");
    void* vkLib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!vkLib) {
        VK_LOGE("Falha no dlopen(libvulkan.so): %s", dlerror());
        status = "dlopen libvulkan.so failed";
        return false;
    }

    VulkanApi api{};
    if (!loadVulkanApi(vkLib, api)) {
        status = "dlsym Vulkan failed";
        dlclose(vkLib);
        return false;
    }
    VK_LOGI("Passo 1 OK: libvulkan.so e simbolos carregados");

    std::vector<const char*> exts;
    if (hasInstanceExtension(api, VK_KHR_SURFACE_EXTENSION_NAME)) {
        exts.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
    }
    if (hasInstanceExtension(api, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) {
        exts.push_back(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);
    }
    VK_LOGI("Passo 2: extensoes de instancia habilitadas = %zu", exts.size());

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "VOLT-NX";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "VOLT-NX";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    // Request Vulkan 1.0 for broad Android driver compatibility; use newer
    // functionality only after checking the device and extension capabilities.
    appInfo.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo instInfo{};
    instInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instInfo.pApplicationInfo = &appInfo;
    instInfo.enabledExtensionCount = static_cast<uint32_t>(exts.size());
    instInfo.ppEnabledExtensionNames = exts.empty() ? nullptr : exts.data();

    VkInstance instance = VK_NULL_HANDLE;
    VkResult res = api.vkCreateInstance(&instInfo, nullptr, &instance);
    if (res != VK_SUCCESS || instance == VK_NULL_HANDLE) {
        VK_LOGE("Falha em vkCreateInstance: VkResult=%d", static_cast<int>(res));
        status = "vkCreateInstance failed";
        dlclose(vkLib);
        return false;
    }
    VK_LOGI("Passo 3 OK: VkInstance criada");

    uint32_t gpuCount = 0;
    res = api.vkEnumeratePhysicalDevices(instance, &gpuCount, nullptr);
    if (res != VK_SUCCESS || gpuCount == 0) {
        VK_LOGE("Falha em vkEnumeratePhysicalDevices: VkResult=%d count=%u", static_cast<int>(res), gpuCount);
        status = "vkEnumeratePhysicalDevices failed";
        api.vkDestroyInstance(instance, nullptr);
        dlclose(vkLib);
        return false;
    }

    std::vector<VkPhysicalDevice> gpus(gpuCount);
    res = api.vkEnumeratePhysicalDevices(instance, &gpuCount, gpus.data());
    if (res != VK_SUCCESS || gpuCount == 0) {
        status = "Physical device enumeration failed";
        api.vkDestroyInstance(instance, nullptr);
        dlclose(vkLib);
        return false;
    }

    // Do not assume device zero is usable. Inspect every adapter and select
    // one that exposes a non-empty graphics queue family.
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props{};
    uint32_t graphicsQueueFamily = UINT32_MAX;
    int bestScore = -1;
    for (VkPhysicalDevice candidate : gpus) {
        VkPhysicalDeviceProperties candidateProps{};
        api.vkGetPhysicalDeviceProperties(candidate, &candidateProps);
        uint32_t qCount = 0;
        api.vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qCount, nullptr);
        if (qCount == 0) continue;
        std::vector<VkQueueFamilyProperties> qProps(qCount);
        api.vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qCount, qProps.data());

        uint32_t candidateFamily = UINT32_MAX;
        for (uint32_t i = 0; i < qCount; ++i) {
            if (qProps[i].queueCount > 0 &&
                (qProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                candidateFamily = i;
                break;
            }
        }
        if (candidateFamily == UINT32_MAX) continue;

        int score = static_cast<int>(candidateProps.apiVersion);
        if (candidateProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 100000;
        else if (candidateProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 50000;
        else if (candidateProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU) score += 10000;
        if (score > bestScore) {
            bestScore = score;
            phys = candidate;
            props = candidateProps;
            graphicsQueueFamily = candidateFamily;
        }
    }
    if (phys == VK_NULL_HANDLE || graphicsQueueFamily == UINT32_MAX) {
        VK_LOGE("Nenhum dispositivo Vulkan com fila grafica utilizavel");
        status = "No usable graphics device/queue";
        api.vkDestroyInstance(instance, nullptr);
        dlclose(vkLib);
        return false;
    }
    VK_LOGI("GPU selecionada: %s (vendor=0x%X device=0x%X api=0x%X family=%u)",
            props.deviceName, props.vendorID, props.deviceID, props.apiVersion,
            graphicsQueueFamily);

    float priority = 1.0f;
    VkDeviceQueueCreateInfo qInfo{};
    qInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qInfo.queueFamilyIndex = graphicsQueueFamily;
    qInfo.queueCount = 1;
    qInfo.pQueuePriorities = &priority;

    VkDeviceCreateInfo devInfo{};
    devInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    devInfo.queueCreateInfoCount = 1;
    devInfo.pQueueCreateInfos = &qInfo;

    VkDevice device = VK_NULL_HANDLE;
    res = api.vkCreateDevice(phys, &devInfo, nullptr, &device);
    if (res != VK_SUCCESS || device == VK_NULL_HANDLE) {
        VK_LOGE("Falha em vkCreateDevice: VkResult=%d", static_cast<int>(res));
        status = "vkCreateDevice failed";
        api.vkDestroyInstance(instance, nullptr);
        dlclose(vkLib);
        return false;
    }
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    api.vkGetDeviceQueue(device, graphicsQueueFamily, 0, &graphicsQueue);
    if (graphicsQueue == VK_NULL_HANDLE) {
        VK_LOGE("vkGetDeviceQueue retornou VK_NULL_HANDLE");
        status = "vkGetDeviceQueue failed";
        api.vkDestroyDevice(device, nullptr);
        api.vkDestroyInstance(instance, nullptr);
        dlclose(vkLib);
        return false;
    }
    VK_LOGI("Passo 5 OK: VkDevice e VkQueue criadas na family %u", graphicsQueueFamily);

    vulkanAvailable = true;
    hasGraphicsQueue = true;
    graphicsQueueFamilyIndex = graphicsQueueFamily;
    deviceName = props.deviceName;
    apiVersion = formatApiVersion(props.apiVersion);
    status = "Minimal Vulkan test OK";

    if (vkLib_ == nullptr) vkLib_ = vkLib;
    else dlclose(vkLib);

    if (instance_ == nullptr) instance_ = instance;
    else api.vkDestroyInstance(instance, nullptr);

    if (physicalDevice_ == nullptr) physicalDevice_ = phys;

    if (device_ == nullptr) device_ = device;
    else api.vkDestroyDevice(device, nullptr);
    graphicsQueue_ = graphicsQueue;

    VK_LOGI("Teste minimo Vulkan concluido com sucesso!");
    return true;
}

void VkContext::probeVulkan() {
    initializeMinimalTest();
}

void VkContext::attachAndroidSurface(void* nativeWindow) {
    nativeWindow_ = nativeWindow;
    surfaceReady = (nativeWindow != nullptr);
}

void VkContext::detachAndroidSurface() {
    nativeWindow_ = nullptr;
    surfaceReady = false;
}

void VkContext::syncFromGpuState(const GpuState& gpu) {
    viewportWidth = gpu.viewportWidth();
    viewportHeight = gpu.viewportHeight();
    boundShader = gpu.boundShader();
    frameCount = gpu.frameCount();
    drawCalls = gpu.drawCalls();
    clearCalls = gpu.clearCalls();
}

std::string VkContext::summary() const {
    std::ostringstream oss;
    oss << "VK[" << deviceName << " v" << apiVersion
        << " avail=" << (vulkanAvailable ? "1" : "0")
        << " q=" << graphicsQueueFamilyIndex
        << " surf=" << (surfaceReady ? "1" : "0")
        << " status=" << status << "]";
    return oss.str();
}
