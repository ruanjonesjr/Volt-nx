#pragma once
#include <cstddef>
#include <cstdint>

struct Cpu;
class Memory;

struct Aarch64ExecStats {
    size_t stepsExecuted = 0;
    size_t svcsHit = 0;
    bool stoppedOnRet = false;
    bool hitUnknown = false;
    bool memoryFault = false;
    uint64_t faultAddress = 0;
};

Aarch64ExecStats runAarch64Basic(Cpu& cpu, Memory& mem, uint64_t entryPc, size_t maxSteps);
