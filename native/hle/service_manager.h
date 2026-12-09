#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class ServiceManager {
public:
    ServiceManager();

    bool registerService(const std::string& name, uint32_t portHandle);
    bool hasService(const std::string& name) const;
    uint32_t getPort(const std::string& name) const;
    std::vector<std::string> listServices() const;
    std::string status() const;

private:
    std::unordered_map<std::string, uint32_t> services_;
    uint32_t nextHandle_ = 0x1000U;
};
