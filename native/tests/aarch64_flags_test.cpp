#include "aarch64_executor.h"
#include "cpu.h"
#include "memory.h"
#include <cassert>
#include <cstdint>

static void runOne(uint32_t instruction, Cpu& cpu) {
    Memory memory(0x1000);
    memory.write32(0, instruction);
    memory.write32(4, 0xD65F03C0U); // RET
    cpu.x[30] = 8;
    const auto result = runAarch64Basic(cpu, memory, 0, 4);
    assert(result.stoppedOnRet);
}

int main() {
    // SUBS X0, X0, #1: zero minus one => N=1, Z=0, C=0, V=0.
    {
        Cpu cpu;
        cpu.x[0] = 0;
        runOne(0xF1000400U, cpu);
        assert(cpu.x[0] == UINT64_MAX);
        assert(cpu.flagN && !cpu.flagZ && !cpu.flagC && !cpu.flagV);
    }
    // SUBS W0, W0, #1 must use 32-bit flags and zero-extend the result.
    {
        Cpu cpu;
        cpu.x[0] = 0;
        runOne(0x71000400U, cpu);
        assert(cpu.x[0] == 0xFFFFFFFFULL);
        assert(cpu.flagN && !cpu.flagZ && !cpu.flagC && !cpu.flagV);
    }
    // ADDS X0, X0, #1 at signed maximum sets N and V, but not C.
    {
        Cpu cpu;
        cpu.x[0] = 0x7FFFFFFFFFFFFFFFULL;
        runOne(0xB1000400U, cpu);
        assert(cpu.x[0] == 0x8000000000000000ULL);
        assert(cpu.flagN && !cpu.flagZ && !cpu.flagC && cpu.flagV);
    }
    // ADDS X0, X0, #1 at UINT64_MAX wraps and sets carry, but not overflow.
    {
        Cpu cpu;
        cpu.x[0] = UINT64_MAX;
        runOne(0xB1000400U, cpu);
        assert(cpu.x[0] == 0);
        assert(!cpu.flagN && cpu.flagZ && cpu.flagC && !cpu.flagV);
    }
    // CMP X0, #1 is SUBS to XZR and updates flags without changing X0.
    {
        Cpu cpu;
        cpu.x[0] = 1;
        runOne(0xF100041FU, cpu);
        assert(cpu.x[0] == 1);
        assert(!cpu.flagN && cpu.flagZ && cpu.flagC && !cpu.flagV);
    }
    // All signed/unsigned condition families consume the full NZCV state.
    {
        Memory memory(0x1000);
        memory.write32(0, 0x54000048U); // B.HI +8
        memory.write32(4, 0xD503201FU); // NOP at fall-through
        Cpu cpu;
        cpu.flagN = false; cpu.flagZ = false; cpu.flagC = true; cpu.flagV = false;
        const auto result = runAarch64Basic(cpu, memory, 0, 1);
        assert(result.stepsExecuted == 1U && cpu.pc == 8U);
    }
    {
        Memory memory(0x1000);
        memory.write32(0, 0x54000048U); // B.HI +8
        Cpu cpu;
        cpu.flagN = true; cpu.flagZ = false; cpu.flagC = false; cpu.flagV = true;
        const auto result = runAarch64Basic(cpu, memory, 0, 1);
        assert(result.stepsExecuted == 1U && cpu.pc == 4U);
    }
    // 32-bit ADDS W0, W0, #1 detects signed overflow at INT32_MAX.
    {
        Cpu cpu;
        cpu.x[0] = 0x7FFFFFFFULL;
        runOne(0x31000400U, cpu);
        assert(cpu.x[0] == 0x80000000ULL);
        assert(cpu.flagN && !cpu.flagZ && !cpu.flagC && cpu.flagV);
    }
    // ADD/SUB immediate bit 22 shifts the immediate by twelve.
    {
        Cpu cpu;
        cpu.x[0] = 0x1000ULL;
        runOne(0x91400400U, cpu); // ADD X0, X0, #1, LSL #12
        assert(cpu.x[0] == 0x2000ULL);
    }
    // Guest loads must read mapped data and preserve the architectural width.
    {
        Memory memory(0x1000);
        assert(memory.mapRegion(0x200, 0x100, "test_data", false));
        memory.write32(0x200, 0xA1B2C3D4U);
        memory.write32(0, 0xB9400020U); // LDR W0, [X1]
        Cpu cpu;
        cpu.x[1] = 0x200;
        const auto result = runAarch64Basic(cpu, memory, 0, 1);
        assert(!result.memoryFault && result.stepsExecuted == 1U);
        assert(cpu.x[0] == 0xA1B2C3D4ULL && cpu.pc == 4U);
    }
    // An unmapped load traps instead of silently returning zero and advancing.
    {
        Memory memory(0x1000);
        memory.write32(0, 0xB9400020U); // LDR W0, [X1]
        Cpu cpu;
        cpu.x[0] = 0xDEADBEEFULL;
        cpu.x[1] = 0x300;
        const auto result = runAarch64Basic(cpu, memory, 0, 1);
        assert(result.memoryFault && result.faultAddress == 0x300U);
        assert(result.stepsExecuted == 1U && cpu.pc == 0U);
        assert(cpu.x[0] == 0xDEADBEEFULL);
    }
    // A pair store is all-or-nothing when the target range is not mapped.
    {
        Memory memory(0x1000);
        assert(memory.mapRegion(0x300, 8, "short_data", false));
        memory.write32(0, 0xA9000820U); // STP X0, X2, [X1]
        Cpu cpu;
        cpu.x[0] = 0x1122334455667788ULL;
        cpu.x[1] = 0x300;
        cpu.x[2] = 0x8877665544332211ULL;
        const auto result = runAarch64Basic(cpu, memory, 0, 1);
        assert(result.memoryFault && result.faultAddress == 0x300U);
        assert(memory.read32(0x300) == 0U && memory.read32(0x304) == 0U);
        assert(cpu.pc == 0U);
    }
    return 0;
}
