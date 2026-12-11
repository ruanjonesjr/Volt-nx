#include "android_presenter.h"
#include <algorithm>
#include <cstring>
#include <sstream>

namespace {
template <typename T>
bool loadInstance(VkInstance instance, const char* name, T& fn) {
    fn = reinterpret_cast<T>(vkGetInstanceProcAddr(instance, name));
    return fn != nullptr;
}
template <typename T>
bool loadDevice(VkDevice device, const char* name, T& fn) {
    fn = reinterpret_cast<T>(vkGetDeviceProcAddr(device, name));
    return fn != nullptr;
}
bool hasDeviceExtension(VkPhysicalDevice gpu, const char* wanted) {
    uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr) != VK_SUCCESS) return false;
    std::vector<VkExtensionProperties> extensions(count);
    if (vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, extensions.data()) != VK_SUCCESS) return false;
    for (const auto& ext : extensions) if (std::strcmp(ext.extensionName, wanted) == 0) return true;
    return false;
}
}

AndroidVulkanPresenter::~AndroidVulkanPresenter() { detach(); }

void AndroidVulkanPresenter::setError(const char* operation, VkResult result) {
    std::ostringstream out;
    out << operation << " falhou (VkResult=" << static_cast<int>(result) << ")";
    status_ = out.str();
}

bool AndroidVulkanPresenter::attach(ANativeWindow* window, uint32_t width, uint32_t height) {
    detach();
    if (!window) { status_ = "Surface Android nula"; return false; }
    window_ = window; // Recebe a referência criada por ANativeWindow_fromSurface.
    width_ = std::max(1U, width);
    height_ = std::max(1U, height);
    const int geometryResult = ANativeWindow_setBuffersGeometry(
        window_, static_cast<int32_t>(width_), static_cast<int32_t>(height_),
        WINDOW_FORMAT_RGBA_8888);
    if (geometryResult < 0) {
        status_ = "ANativeWindow_setBuffersGeometry falhou";
        detach();
        return false;
    }
    if (!createInstanceAndSurface() || !selectDeviceAndQueue() ||
        !createSwapchain() || !createRenderResources()) {
        detach();
        return false;
    }
    status_ = "Swapchain Android pronta; aguardando apresentação";
    return true;
}

bool AndroidVulkanPresenter::createInstanceAndSurface() {
    const char* extensions[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME };
    uint32_t extensionCount = 0;
    VkResult result = vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
    if (result != VK_SUCCESS) { setError("Enumerar extensões de instância", result); return false; }
    std::vector<VkExtensionProperties> available(extensionCount);
    result = vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, available.data());
    if (result != VK_SUCCESS) { setError("Ler extensões de instância", result); return false; }
    for (const char* required : extensions) {
        bool found = false;
        for (const auto& ext : available) if (std::strcmp(ext.extensionName, required) == 0) found = true;
        if (!found) { status_ = std::string("Extensão de instância ausente: ") + required; return false; }
    }

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "VOLT-NX";
    app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    app.pEngineName = "VOLT-NX";
    app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = 2;
    info.ppEnabledExtensionNames = extensions;
    result = vkCreateInstance(&info, nullptr, &instance_);
    if (result != VK_SUCCESS) { setError("vkCreateInstance", result); return false; }

    if (!loadInstance(instance_, "vkCreateAndroidSurfaceKHR", createAndroidSurface_) ||
        !loadInstance(instance_, "vkDestroySurfaceKHR", destroySurface_) ||
        !loadInstance(instance_, "vkGetPhysicalDeviceSurfaceSupportKHR", getSurfaceSupport_) ||
        !loadInstance(instance_, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR", getSurfaceCapabilities_) ||
        !loadInstance(instance_, "vkGetPhysicalDeviceSurfaceFormatsKHR", getSurfaceFormats_) ||
        !loadInstance(instance_, "vkGetPhysicalDeviceSurfacePresentModesKHR", getPresentModes_)) {
        status_ = "Loader Vulkan não expôs as funções de superfície Android";
        return false;
    }
    VkAndroidSurfaceCreateInfoKHR surfaceInfo{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    surfaceInfo.window = window_;
    result = createAndroidSurface_(instance_, &surfaceInfo, nullptr, &surface_);
    if (result != VK_SUCCESS) { setError("vkCreateAndroidSurfaceKHR", result); return false; }
    return true;
}

bool AndroidVulkanPresenter::selectDeviceAndQueue() {
    uint32_t count = 0;
    VkResult result = vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    if (result != VK_SUCCESS || count == 0) { status_ = "Nenhuma GPU Vulkan encontrada"; return false; }
    std::vector<VkPhysicalDevice> devices(count);
    result = vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    if (result != VK_SUCCESS) { setError("vkEnumeratePhysicalDevices", result); return false; }

    for (VkPhysicalDevice gpu : devices) {
        if (!hasDeviceExtension(gpu, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;
        uint32_t qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, queues.data());
        for (uint32_t i = 0; i < qCount; ++i) {
            VkBool32 present = VK_FALSE;
            if ((queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) continue;
            result = getSurfaceSupport_(gpu, i, surface_, &present);
            if (result == VK_SUCCESS && present) {
                physicalDevice_ = gpu;
                queueFamily_ = i;
                VkPhysicalDeviceProperties props{};
                vkGetPhysicalDeviceProperties(gpu, &props);
                gpuName_ = props.deviceName;
                break;
            }
        }
        if (physicalDevice_ != VK_NULL_HANDLE) break;
    }
    if (physicalDevice_ == VK_NULL_HANDLE) {
        status_ = "Nenhuma fila suporta gráficos + apresentação nesta Surface";
        return false;
    }

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueFamilyIndex = queueFamily_;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;
    const char* deviceExtensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = 1;
    deviceInfo.ppEnabledExtensionNames = deviceExtensions;
    result = vkCreateDevice(physicalDevice_, &deviceInfo, nullptr, &device_);
    if (result != VK_SUCCESS) { setError("vkCreateDevice(swapchain)", result); return false; }
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);

    if (!loadDevice(device_, "vkCreateSwapchainKHR", createSwapchain_) ||
        !loadDevice(device_, "vkDestroySwapchainKHR", destroySwapchain_) ||
        !loadDevice(device_, "vkGetSwapchainImagesKHR", getSwapchainImages_) ||
        !loadDevice(device_, "vkAcquireNextImageKHR", acquireNextImage_) ||
        !loadDevice(device_, "vkQueuePresentKHR", queuePresent_)) {
        status_ = "Loader Vulkan não expôs as funções da swapchain";
        return false;
    }
    return true;
}

bool AndroidVulkanPresenter::createSwapchain() {
    VkSurfaceCapabilitiesKHR caps{};
    VkResult result = getSurfaceCapabilities_(physicalDevice_, surface_, &caps);
    if (result != VK_SUCCESS) { setError("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", result); return false; }
    uint32_t formatCount = 0;
    result = getSurfaceFormats_(physicalDevice_, surface_, &formatCount, nullptr);
    if (result != VK_SUCCESS || formatCount == 0) { status_ = "Surface sem formatos suportados"; return false; }
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    result = getSurfaceFormats_(physicalDevice_, surface_, &formatCount, formats.data());
    if (result != VK_SUCCESS) { setError("vkGetPhysicalDeviceSurfaceFormatsKHR", result); return false; }
    VkSurfaceFormatKHR chosen = formats.front();
    for (const auto& f : formats) {
        if (f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM) {
            chosen = f; break;
        }
    }
    colorFormat_ = chosen.format;
    if (caps.currentExtent.width != UINT32_MAX) extent_ = caps.currentExtent;
    else {
        extent_.width = std::clamp(width_, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent_.height = std::clamp(height_, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount && imageCount > caps.maxImageCount) imageCount = caps.maxImageCount;
    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = surface_;
    info.minImageCount = imageCount;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent_;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    const VkCompositeAlphaFlagBitsKHR alphaCandidates[] = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
    };
    bool alphaSelected = false;
    for (VkCompositeAlphaFlagBitsKHR candidate : alphaCandidates) {
        if ((caps.supportedCompositeAlpha & candidate) != 0U) {
            info.compositeAlpha = candidate;
            alphaSelected = true;
            break;
        }
    }
    if (!alphaSelected) {
        status_ = "Surface não oferece modo de composição alpha compatível";
        return false;
    }
    // FIFO is the only present mode guaranteed by the Vulkan specification.
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    result = createSwapchain_(device_, &info, nullptr, &swapchain_);
    if (result != VK_SUCCESS) { setError("vkCreateSwapchainKHR", result); return false; }
    result = getSwapchainImages_(device_, swapchain_, &imageCount, nullptr);
    if (result != VK_SUCCESS || imageCount == 0) { status_ = "Swapchain criada sem imagens"; return false; }
    images_.resize(imageCount);
    result = getSwapchainImages_(device_, swapchain_, &imageCount, images_.data());
    if (result != VK_SUCCESS) { setError("vkGetSwapchainImagesKHR", result); return false; }
    return true;
}

bool AndroidVulkanPresenter::createRenderResources() {
    views_.resize(images_.size());
    for (size_t i = 0; i < images_.size(); ++i) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = images_[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = colorFormat_;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.layerCount = 1;
        VkResult result = vkCreateImageView(device_, &view, nullptr, &views_[i]);
        if (result != VK_SUCCESS) { setError("vkCreateImageView", result); return false; }
    }

    VkAttachmentDescription attachment{};
    attachment.format = colorFormat_;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1; rp.pAttachments = &attachment;
    rp.subpassCount = 1; rp.pSubpasses = &subpass;
    rp.dependencyCount = 1; rp.pDependencies = &dependency;
    VkResult result = vkCreateRenderPass(device_, &rp, nullptr, &renderPass_);
    if (result != VK_SUCCESS) { setError("vkCreateRenderPass", result); return false; }

    framebuffers_.resize(views_.size());
    for (size_t i = 0; i < views_.size(); ++i) {
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = renderPass_;
        fb.attachmentCount = 1; fb.pAttachments = &views_[i];
        fb.width = extent_.width; fb.height = extent_.height; fb.layers = 1;
        result = vkCreateFramebuffer(device_, &fb, nullptr, &framebuffers_[i]);
        if (result != VK_SUCCESS) { setError("vkCreateFramebuffer", result); return false; }
    }

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = queueFamily_;
    result = vkCreateCommandPool(device_, &pool, nullptr, &commandPool_);
    if (result != VK_SUCCESS) { setError("vkCreateCommandPool", result); return false; }
    commandBuffers_.resize(images_.size());
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool = commandPool_;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = static_cast<uint32_t>(commandBuffers_.size());
    result = vkAllocateCommandBuffers(device_, &alloc, commandBuffers_.data());
    if (result != VK_SUCCESS) { setError("vkAllocateCommandBuffers", result); return false; }

    VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    result = vkCreateSemaphore(device_, &sem, nullptr, &imageAvailable_);
    if (result != VK_SUCCESS) { setError("vkCreateSemaphore(image)", result); return false; }
    result = vkCreateSemaphore(device_, &sem, nullptr, &renderFinished_);
    if (result != VK_SUCCESS) { setError("vkCreateSemaphore(render)", result); return false; }
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    result = vkCreateFence(device_, &fence, nullptr, &frameFence_);
    if (result != VK_SUCCESS) { setError("vkCreateFence", result); return false; }
    return true;
}

bool AndroidVulkanPresenter::recordClearCommand(uint32_t imageIndex, uint32_t clearColorRgba) {
    if (imageIndex >= commandBuffers_.size() || imageIndex >= framebuffers_.size()) {
        status_ = "Índice de imagem Vulkan inválido";
        return false;
    }
    VkCommandBuffer commandBuffer = commandBuffers_[imageIndex];
    VkResult result = vkResetCommandBuffer(commandBuffer, 0);
    if (result != VK_SUCCESS) { setError("vkResetCommandBuffer", result); return false; }
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    result = vkBeginCommandBuffer(commandBuffer, &begin);
    if (result != VK_SUCCESS) { setError("vkBeginCommandBuffer", result); return false; }

    // O SVC de GPU do núcleo publica CLEAR em RGBA 0xRRGGBBAA.
    // A cor é lida a cada quadro, depois da aquisição da imagem da swapchain.
    VkClearValue clear{};
    clear.color.float32[0] = static_cast<float>((clearColorRgba >> 24U) & 0xFFU) / 255.0f;
    clear.color.float32[1] = static_cast<float>((clearColorRgba >> 16U) & 0xFFU) / 255.0f;
    clear.color.float32[2] = static_cast<float>((clearColorRgba >> 8U) & 0xFFU) / 255.0f;
    clear.color.float32[3] = static_cast<float>(clearColorRgba & 0xFFU) / 255.0f;

    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass = renderPass_;
    pass.framebuffer = framebuffers_[imageIndex];
    pass.renderArea.extent = extent_;
    pass.clearValueCount = 1;
    pass.pClearValues = &clear;
    vkCmdBeginRenderPass(commandBuffer, &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdEndRenderPass(commandBuffer);
    result = vkEndCommandBuffer(commandBuffer);
    if (result != VK_SUCCESS) { setError("vkEndCommandBuffer", result); return false; }
    return true;
}

bool AndroidVulkanPresenter::renderFrame(uint32_t clearColorRgba) {
    if (!device_ || !swapchain_) { status_ = "Render ignorado: Surface/swapchain indisponível"; return false; }
    VkResult result = vkWaitForFences(device_, 1, &frameFence_, VK_TRUE, UINT64_MAX);
    if (result != VK_SUCCESS) { setError("vkWaitForFences", result); return false; }
    uint32_t imageIndex = 0;
    result = acquireNextImage_(device_, swapchain_, UINT64_MAX, imageAvailable_, VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        status_ = "Swapchain desatualizada; recriando recursos";
        recreateSwapchain();
        return false;
    }
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) { setError("vkAcquireNextImageKHR", result); return false; }
    if (!recordClearCommand(imageIndex, clearColorRgba)) return false;
    result = vkResetFences(device_, 1, &frameFence_);
    if (result != VK_SUCCESS) {
        setError("vkResetFences", result);
        return false;
    }
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &imageAvailable_;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1; submit.pCommandBuffers = &commandBuffers_[imageIndex];
    submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &renderFinished_;
    result = vkQueueSubmit(queue_, 1, &submit, frameFence_);
    if (result != VK_SUCCESS) {
        setError("vkQueueSubmit", result);
        // A failed submit will not signal the reset fence. Replace it with a
        // signaled fence so the next frame cannot wait forever on dead work.
        vkDestroyFence(device_, frameFence_, nullptr);
        frameFence_ = VK_NULL_HANDLE;
        VkFenceCreateInfo recoveryFence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        recoveryFence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        const VkResult recovery = vkCreateFence(device_, &recoveryFence, nullptr, &frameFence_);
        if (recovery != VK_SUCCESS) {
            setError("vkCreateFence(recovery)", recovery);
            return false;
        }
        return false;
    }
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1; present.pWaitSemaphores = &renderFinished_;
    present.swapchainCount = 1; present.pSwapchains = &swapchain_;
    present.pImageIndices = &imageIndex;
    result = queuePresent_(queue_, &present);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        ++presentedFrames_;
        status_ = "Swapchain alterada durante apresentação; recriando recursos";
        recreateSwapchain();
        return false;
    }
    if (result != VK_SUCCESS) { setError("vkQueuePresentKHR", result); return false; }
    ++presentedFrames_;
    status_ = "Quadro Vulkan apresentado #" + std::to_string(presentedFrames_);
    return true;
}

bool AndroidVulkanPresenter::recreateSwapchain() {
    if (!device_ || !surface_) {
        status_ = "Não é possível recriar a swapchain sem dispositivo e Surface";
        return false;
    }
    VkResult result = vkDeviceWaitIdle(device_);
    if (result != VK_SUCCESS) {
        setError("vkDeviceWaitIdle(recriar swapchain)", result);
        return false;
    }
    destroySwapchainResources();
    if (!createSwapchain() || !createRenderResources()) {
        const std::string previousError = status_;
        destroySwapchainResources();
        status_ = "Falha ao recriar swapchain: " + previousError;
        return false;
    }
    status_ = "Swapchain Android recriada";
    return true;
}

bool AndroidVulkanPresenter::resize(uint32_t width, uint32_t height) {
    width_ = std::max(1U, width);
    height_ = std::max(1U, height);
    if (!window_) {
        status_ = "Resize ignorado: janela Android indisponível";
        return false;
    }
    const int geometryResult = ANativeWindow_setBuffersGeometry(
        window_, static_cast<int32_t>(width_), static_cast<int32_t>(height_),
        WINDOW_FORMAT_RGBA_8888);
    if (geometryResult < 0) {
        status_ = "ANativeWindow_setBuffersGeometry falhou durante resize";
        return false;
    }
    return recreateSwapchain();
}

void AndroidVulkanPresenter::destroySwapchainResources() {
    if (!device_) return;
    vkDeviceWaitIdle(device_);
    if (frameFence_) vkDestroyFence(device_, frameFence_, nullptr);
    if (imageAvailable_) vkDestroySemaphore(device_, imageAvailable_, nullptr);
    if (renderFinished_) vkDestroySemaphore(device_, renderFinished_, nullptr);
    if (commandPool_) vkDestroyCommandPool(device_, commandPool_, nullptr);
    for (auto fb : framebuffers_) if (fb) vkDestroyFramebuffer(device_, fb, nullptr);
    if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
    for (auto view : views_) if (view) vkDestroyImageView(device_, view, nullptr);
    if (swapchain_ && destroySwapchain_) destroySwapchain_(device_, swapchain_, nullptr);
    frameFence_ = VK_NULL_HANDLE; imageAvailable_ = VK_NULL_HANDLE; renderFinished_ = VK_NULL_HANDLE;
    commandPool_ = VK_NULL_HANDLE; renderPass_ = VK_NULL_HANDLE; swapchain_ = VK_NULL_HANDLE;
    framebuffers_.clear(); views_.clear(); images_.clear(); commandBuffers_.clear();
}

void AndroidVulkanPresenter::detach() {
    if (device_) {
        destroySwapchainResources();
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    if (surface_ && destroySurface_ && instance_) destroySurface_(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
    if (instance_) vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    physicalDevice_ = VK_NULL_HANDLE; queue_ = VK_NULL_HANDLE; queueFamily_ = UINT32_MAX;
    if (window_) ANativeWindow_release(window_);
    window_ = nullptr;
    createAndroidSurface_ = nullptr; destroySurface_ = nullptr; getSurfaceSupport_ = nullptr;
    getSurfaceCapabilities_ = nullptr; getSurfaceFormats_ = nullptr; getPresentModes_ = nullptr;
    createSwapchain_ = nullptr; destroySwapchain_ = nullptr; getSwapchainImages_ = nullptr;
    acquireNextImage_ = nullptr; queuePresent_ = nullptr;
    status_ = "Vulkan presenter parado";
}

