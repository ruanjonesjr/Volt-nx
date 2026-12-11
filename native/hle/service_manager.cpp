#include "service_manager.h"
#include <sstream>

ServiceManager::ServiceManager() {
    registerService("sm:", 0x1000U);
    registerService("hid", 0x1001U);
    registerService("time:s", 0x1002U);
    registerService("vi:m", 0x1003U);
    registerService("vi:u", 0x1003U);
    registerService("nvdrv", 0x1004U);
    registerService("nvdrv:a", 0x1004U);
    registerService("nvdrv:s", 0x1004U);
    registerService("acc:u0", 0x1005U);
    registerService("fsp-srv", 0x1006U);
    registerService("fsp-ldr", 0x1006U);
    registerService("appletOE", 0x1007U);
    registerService("audout:u", 0x1008U);
    registerService("audout:d", 0x1008U);
    registerService("audren:u", 0x1008U);
    registerService("lm", 0x1009U);
    registerService("set:sys", 0x100AU);
    registerService("set", 0x100BU);
    registerService("apm:p", 0x100CU);
    registerService("apm:sys", 0x100DU);
}

bool ServiceManager::registerService(const std::string& name, uint32_t portHandle) {
    if (name.empty()) return false;
    uint32_t h = (portHandle != 0U) ? portHandle : nextHandle_++;
    services_[name] = h;
    return true;
}

bool ServiceManager::hasService(const std::string& name) const {
    return services_.find(name) != services_.end();
}

uint32_t ServiceManager::getPort(const std::string& name) const {
    auto it = services_.find(name);
    return (it != services_.end()) ? it->second : 0U;
}

std::vector<std::string> ServiceManager::listServices() const {
    std::vector<std::string> out;
    out.reserve(services_.size());
    for (const auto& kv : services_) out.push_back(kv.first);
    return out;
}

std::string ServiceManager::status() const {
    std::ostringstream oss;
    oss << "Services=" << services_.size();
    return oss.str();
}
