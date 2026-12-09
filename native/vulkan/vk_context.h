#pragma once
#include <string>

struct VkContext {
    std::string deviceName = "Android Vulkan / Mali-GPU (Simulado)";
    std::string apiVersion = "1.1";
    std::string status = "Sonda inicial OK (sem crash)";

    VkContext();
};
