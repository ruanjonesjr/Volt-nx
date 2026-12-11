#pragma once
#include <cstdint>

class CpuContext;
class Memory;

enum class Aarch64StopReason {
    None,
    StepBudgetReached,
    SvcCall,
    InvalidInstruction,
    MemoryFault
};

struct Aarch64RunResult {
    Aarch64StopReason stopReason = Aarch64StopReason::None;
    uint64_t stepsExecuted = 0ULL;
    uint32_t lastInstruction = 0U;
    uint16_t lastSvcImm = 0U;
    uint64_t faultAddress = 0ULL;
};

class Aarch64Runner {
public:
    Aarch64RunResult stepOnce(CpuContext& cpu, Memory& mem);
    Aarch64RunResult run(CpuContext& cpu, Memory& mem, uint64_t maxSteps);
};
