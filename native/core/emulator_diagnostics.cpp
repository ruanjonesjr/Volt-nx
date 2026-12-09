#include "emulator_diagnostics.h"
#include "cpu_context.h"
#include "gpu_state.h"
#include "service_manager.h"
#include "system_timer.h"
#include <iomanip>
#include <sstream>

namespace {
std::string formatFlags(const NzcvFlags& f) {
    std::string out;
    out.push_back(f.n ? 'N' : '-');
    out.push_back(f.z ? 'Z' : '-');
    out.push_back(f.c ? 'C' : '-');
    out.push_back(f.v ? 'V' : '-');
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
            << " X0=0x" << cpu->getX(0)
            << " NZCV=" << formatFlags(cpu->nzcv())
            << std::dec << " INSNS=" << cpu->executedInstructions() << "]";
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
