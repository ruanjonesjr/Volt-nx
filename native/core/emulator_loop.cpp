#include "emulator_loop.h"
#include "cpu_context.h"
#include "memory.h"
#include "system_timer.h"

EmulatorLoop::EmulatorLoop(Aarch64Runner& runner, SvcDispatcher& svc, SystemTimer* timer)
    : runner_(runner), svc_(svc), timer_(timer) {}

EmulatorLoopResult EmulatorLoop::run(CpuContext& cpu, Memory& mem, uint64_t maxSteps, uint64_t ticksPerStep) {
    EmulatorLoopResult out{};
    uint64_t remaining = maxSteps;

    while (remaining > 0ULL) {
        Aarch64RunResult stepRes = runner_.run(cpu, mem, remaining);
        out.totalSteps += stepRes.stepsExecuted;
        remaining = (stepRes.stepsExecuted <= remaining) ? (remaining - stepRes.stepsExecuted) : 0ULL;

        if (timer_ != nullptr && ticksPerStep > 0ULL && stepRes.stepsExecuted > 0ULL) {
            timer_->advanceTicks(stepRes.stepsExecuted * ticksPerStep);
        }

        if (stepRes.stopReason == Aarch64StopReason::SvcCall) {
            ++out.svcCount;
            out.lastSvcImm = stepRes.lastSvcImm;

            SvcDispatchOutcome svcOut = svc_.dispatch(stepRes.lastSvcImm, cpu);
            out.lastSvcResult = svcOut.resultCode;

            if (!svcOut.handled) {
                out.stopReason = EmulatorStopReason::UnhandledSvc;
                return out;
            }
            if (svcOut.shouldStop) {
                out.stopReason = EmulatorStopReason::ExitedByGuest;
                return out;
            }
            continue;
        }

        if (stepRes.stopReason == Aarch64StopReason::InvalidInstruction) {
            out.stopReason = EmulatorStopReason::InvalidInstruction;
            return out;
        }
        if (stepRes.stopReason == Aarch64StopReason::MemoryFault) {
            out.stopReason = EmulatorStopReason::MemoryFault;
            return out;
        }
        if (stepRes.stopReason == Aarch64StopReason::StepBudgetReached) {
            out.stopReason = EmulatorStopReason::BudgetExhausted;
            return out;
        }
    }

    out.stopReason = EmulatorStopReason::BudgetExhausted;
    return out;
}
