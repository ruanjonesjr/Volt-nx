#include "emulator_loop.h"
#include "cpu_context.h"
#include "memory.h"
#include "scheduler.h"
#include "system_timer.h"
#include <algorithm>

EmulatorLoop::EmulatorLoop(Aarch64Runner& runner, SvcDispatcher& svc, SystemTimer* timer)
    : runner_(runner), svc_(svc), timer_(timer) {}

EmulatorLoopResult EmulatorLoop::run(CpuContext& cpu, Memory& mem, uint64_t maxSteps, uint64_t ticksPerStep) {
    EmulatorLoopResult out{};
    uint64_t remaining = maxSteps;
    while (remaining > 0ULL) {
        Aarch64RunResult stepRes = runner_.run(cpu, mem, remaining);
        out.totalSteps += stepRes.stepsExecuted;
        remaining -= std::min(remaining, stepRes.stepsExecuted);
        if (timer_ != nullptr && ticksPerStep > 0ULL && stepRes.stepsExecuted > 0ULL)
            timer_->advanceTicks(stepRes.stepsExecuted * ticksPerStep);
        if (stepRes.stopReason == Aarch64StopReason::SvcCall) {
            ++out.svcCount;
            out.lastSvcImm = stepRes.lastSvcImm;
            SvcDispatchOutcome svcOut = svc_.dispatch(stepRes.lastSvcImm, cpu);
            out.lastSvcResult = svcOut.resultCode;
            if (!svcOut.handled) { out.stopReason = EmulatorStopReason::UnhandledSvc; return out; }
            if (svcOut.shouldStop) { out.stopReason = EmulatorStopReason::ExitedByGuest; return out; }
            continue;
        }
        if (stepRes.stopReason == Aarch64StopReason::InvalidInstruction) {
            out.stopReason = EmulatorStopReason::InvalidInstruction; return out;
        }
        if (stepRes.stopReason == Aarch64StopReason::MemoryFault) {
            out.faultAddress = stepRes.faultAddress;
            out.stopReason = EmulatorStopReason::MemoryFault; return out;
        }
        if (stepRes.stopReason == Aarch64StopReason::StepBudgetReached) {
            out.stopReason = EmulatorStopReason::BudgetExhausted; return out;
        }
    }
    out.stopReason = EmulatorStopReason::BudgetExhausted;
    return out;
}

EmulatorLoopResult EmulatorLoop::runScheduled(HleScheduler& scheduler, Memory& mem, uint64_t maxSteps,
                                               uint64_t quantumSteps, uint64_t ticksPerStep) {
    EmulatorLoopResult out{};
    if (quantumSteps == 0ULL) quantumSteps = 1ULL;
    uint64_t remaining = maxSteps;

    while (remaining > 0ULL) {
        if (scheduler.activeContext() == nullptr) scheduler.tick();
        CpuContext* context = scheduler.activeContext();
        if (context == nullptr) {
            out.stopReason = EmulatorStopReason::NoRunnableThreads;
            return out;
        }

        const uint32_t runningId = scheduler.activeThreadId();
        const uint64_t budget = std::min(remaining, quantumSteps);
        Aarch64RunResult runResult = runner_.run(*context, mem, budget);
        out.totalSteps += runResult.stepsExecuted;
        remaining -= std::min(remaining, runResult.stepsExecuted);
        if (timer_ != nullptr && ticksPerStep > 0ULL && runResult.stepsExecuted > 0ULL)
            timer_->advanceTicks(runResult.stepsExecuted * ticksPerStep);

        if (runResult.stopReason == Aarch64StopReason::SvcCall) {
            ++out.svcCount;
            out.lastSvcImm = runResult.lastSvcImm;
            SvcDispatchOutcome svcOut = svc_.dispatch(runResult.lastSvcImm, *context);
            out.lastSvcResult = svcOut.resultCode;
            if (!svcOut.handled) { out.stopReason = EmulatorStopReason::UnhandledSvc; return out; }
            if (svcOut.shouldStop) {
                scheduler.terminateThread(runningId);
                scheduler.tick();
                continue;
            }
            // A syscall ends the current quantum; the next pass selects a runnable context.
            scheduler.tick();
            continue;
        }
        if (runResult.stopReason == Aarch64StopReason::InvalidInstruction) {
            out.stopReason = EmulatorStopReason::InvalidInstruction; return out;
        }
        if (runResult.stopReason == Aarch64StopReason::MemoryFault) {
            out.faultAddress = runResult.faultAddress;
            out.stopReason = EmulatorStopReason::MemoryFault; return out;
        }
        if (runResult.stopReason == Aarch64StopReason::StepBudgetReached) {
            scheduler.tick();
            continue;
        }
    }

    out.stopReason = EmulatorStopReason::BudgetExhausted;
    return out;
}
