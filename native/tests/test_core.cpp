#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "aarch64_decoder.h"
#include "aarch64_executor.h"
#include "container_info.h"
#include "cpu.h"
#include "executable_info.h"
#include "gpu.h"
#include "gpu_cmd_parser.h"
#include "input_state.h"
#include "logger.h"
#include "lz4_decode.h"
#include "memory.h"
#include "nso_loader.h"
#include "rom_loader.h"
#include "scheduler.h"
#include "service_manager.h"
#include "svc.h"
#include "vk_context.h"

namespace {
constexpr uint32_t encodeInst(uint8_t op, uint8_t reg, uint16_t imm) {
    return (static_cast<uint32_t>(op) << 24) |
           (static_cast<uint32_t>(reg) << 16) |
           static_cast<uint32_t>(imm);
}

constexpr uint32_t encodeBranch(uint8_t op, int16_t offset) {
    return (static_cast<uint32_t>(op) << 24) |
           (static_cast<uint16_t>(offset) & 0xFFFFU);
}
} // namespace

int main(int argc, char* argv[]) {
    logInfo("CORE", "Inicializando subsistemas do VOLT-NX");

    Cpu cpu;
    Memory mem;
    GpuState gpu;
    VkContext vk;
    HleScheduler sched;
    ServiceManager svcMgr;
    InputState pad;
    pad.press(BTN_A);
    pad.press(BTN_RIGHT);
    pad.lx = 24576;

    uint32_t hidH = svcMgr.getServiceHandle("hid");
    svcMgr.sendCommand(hidH, 1);

    std::vector<uint32_t> program = {
        encodeInst(0x01, 0, 0x1000),
        encodeInst(0x01, 2, 10),
        encodeInst(0x01, 30, 0x10),
        encodeBranch(0x0B, 16),
        encodeInst(0x08, 2, 0x0000),
        encodeInst(0x09, 3, 0x0000),
        encodeInst(0xFF, 0, 0x1A),
        encodeInst(0xFE, 0, 0),
        encodeInst(0x02, 2, 25),
    };

    for (size_t i = 0; i < program.size(); ++i) {
        mem.write32(static_cast<uint64_t>(i * 4), program[i]);
    }

    size_t ran = cpu.run(mem, 0x0000, 128);
    sched.tick(2);

    // Teste rapido de execucao AArch64 basica em 0x00010000
    constexpr uint64_t kArm64Base = 0x00010000ULL;
    mem.write32(kArm64Base + 0, 0xD503201FU); // nop
    mem.write32(kArm64Base + 4, 0x528000A0U); // movz x0, #0x5
    mem.write32(kArm64Base + 8, 0xD65F03C0U); // ret
    Aarch64ExecStats armStats = runAarch64Basic(cpu, mem, kArm64Base, 16);

    constexpr uint64_t kPushAddr = 0x00004000ULL;
    const uint32_t pushWords[] = {
        0x01000000U, 1280U, 720U,
        0x02000000U, 0x1E293BFFU,
        0x03000000U, 36U, 1U,
        0x04000000U
    };
    for (size_t idx = 0; idx < sizeof(pushWords) / sizeof(pushWords[0]); ++idx) {
        mem.write32(kPushAddr + idx * 4, pushWords[idx]);
    }

    gpu.beginFrame();
    gpu.bindShader(2);
    gpu.bindVertexBuffer(0x00001000ULL);
    gpu.bindIndexBuffer(0x00002000ULL);
    GpuCmdStats cmdStats = processGpuPushbuffer(mem, kPushAddr, 16, gpu);

    std::ostringstream oss;
    oss << "Steps=" << ran
        << " | SVCs=" << cpu.svcCount
        << " | X2=" << cpu.x[2]
        << " | X3=" << cpu.x[3]
        << " | ARM64_steps=" << armStats.stepsExecuted
        << " | ARM64_X0=" << cpu.x[0]
        << " | Sched=" << sched.summary()
        << " | SM=" << svcMgr.summary()
        << " | Push=" << cmdStats.summary()
        << " | GPU=" << gpu.summary()
        << " | VK=" << vk.deviceName
        << " | Input=" << pad.summary();
    logInfo("CPU/GPU", oss.str());
    cpu.dumpRegisters();

    std::string targetPath = (argc > 1) ? argv[1] : "CMakeLists.txt";
    RomInfo rom = inspectRomFile(targetPath);
    if (!rom.ok) {
        logError("LOADER", "Falha ao abrir arquivo: " + rom.path);
    } else {
        std::ostringstream romOss;
        romOss << rom.path << " | formato=" << rom.format
               << " | tamanho=" << formatSizeHuman(rom.sizeBytes)
               << " | entradas=" << rom.pfs0Entries.size();
        logInfo("LOADER", romOss.str());
    }

    return 0;
}
