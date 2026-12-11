#pragma once
#include <cstdint>
#include "aarch64_runner.h"
#include "svc_dispatcher.h"

class CpuContext;
class HleScheduler;
class Memory;
class SystemTimer;

enum class EmulatorStopReason {
    BudgetExhausted,
    ExitedByGuest,
    UnhandledSvc,
    InvalidInstruction,
    MemoryFault,
    NoRunnableThreads
};

struct EmulatorLoopResult {
    EmulatorStopReason stopReason = EmulatorStopReason::BudgetExhausted;
    uint64_t totalSteps = 0ULL;
    uint64_t svcCount = 0ULL;
    uint16_t lastSvcImm = 0U;
    uint32_t lastSvcResult = 0U;
    uint64_t faultAddress = 0ULL;
};

class EmulatorLoop {
public:
    EmulatorLoop(Aarch64Runner& runner, SvcDispatcher& svc, SystemTimer* timer = nullptr);

    EmulatorLoopResult run(CpuContext& cpu, Memory& mem, uint64_t maxSteps, uint64_t ticksPerStep = 0ULL);
    EmulatorLoopResult runScheduled(HleScheduler& scheduler, Memory& mem, uint64_t maxSteps,
                                    uint64_t quantumSteps = 10000ULL, uint64_t ticksPerStep = 0ULL);

private:
    Aarch64Runner& runner_;
    SvcDispatcher& svc_;
    SystemTimer* timer_ = nullptr;
};
