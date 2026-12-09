#pragma once
#include <string>

class CpuContext;
class GpuState;
class ServiceManager;
class SystemTimer;

class EmulatorDiagnostics {
public:
    static std::string buildSummary(const CpuContext* cpu,
                                    const ServiceManager* services,
                                    const SystemTimer* timer,
                                    const GpuState* gpu);
};
