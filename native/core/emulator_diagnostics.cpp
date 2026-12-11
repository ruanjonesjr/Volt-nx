#include "emulator_diagnostics.h"
#include "cpu_context.h"
#include "gpu_state.h"
#include "service_manager.h"
#include "system_timer.h"
#include <sstream>

namespace {
std::string formatPstateFlags(uint64_t pstate) {
    const bool n = ((pstate >> 31) & 1ULL) != 0ULL;
    const bool z = ((pstate >> 30) & 1ULL) != 0ULL;
    const bool c = ((pstate >> 29) & 1ULL) != 0ULL;
    const bool v = ((pstate >> 28) & 1ULL) != 0ULL;
    std::string out;
    out.push_back(n ? 'N' : '-');
    out.push_back(z ? 'Z' : '-');
    out.push_back(c ? 'C' : '-');
    out.push_back(v ? 'V' : '-');
    return out;
}
} // namespace

std::string EmulatorDiagnostics::buildSummary(const CpuContext* cpu,
                                              const ServiceManager* services,
                                              const SystemTimer* timer,
                                              const GpuState* gpu) {
    std::ostringstream oss;
    oss << std::hex << std::uppercase;

    if (cpu != nullptr) {
        oss << "CPU[PC=0x" << cpu->pc()
            << " SP=0x" << cpu->sp()
            << " X0=0x" << cpu->x[0]
            << " NZCV=" << formatPstateFlags(cpu->pstate)
            << (cpu->halted ? " HALTED" : "")
            << "]";
    } else {
        oss << "CPU[null]";
    }

    oss << " | ";

    if (services != nullptr) {
        oss << "HLE(" << services->status() << ")";
    } else {
        oss << "HLE(null)";
    }

    if (timer != nullptr) {
        oss << " " << timer->summary();
    }

    oss << " | ";

    if (gpu != nullptr) {
        const auto blend = gpu->blendState();
        const auto sc = gpu->scissorRect();
        oss << "GPU[VP=" << gpu->viewportWidth() << "x" << gpu->viewportHeight()
            << " SHADER=" << gpu->boundShader()
            << " FRAMES=" << gpu->frameCount()
            << " DRAWS=" << gpu->drawCalls()
            << " BLEND=" << (blend.enabled ? "ON" : "OFF")
            << " SCISSOR=" << sc.width << "x" << sc.height << "]";
    } else {
        oss << "GPU[null]";
    }

    return oss.str();
}
