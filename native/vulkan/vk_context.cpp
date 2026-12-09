#include "vk_context.h"
#include "logger.h"

VkContext::VkContext() {
    logInfo("VULKAN", deviceName + " | api=" + apiVersion + " | " + status);
}
