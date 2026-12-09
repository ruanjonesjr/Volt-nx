#include "svc.h"
#include "svc_table.h"
#include "logger.h"
#include <unordered_map>

namespace {
uint64_t g_fakeTickCounter = 19200000ULL;
std::unordered_map<uint16_t, uint64_t> g_svcCounts;
} // namespace

uint64_t handleSvc(uint16_t svcId, uint64_t arg1) {
    g_svcCounts[svcId]++;
    const SvcDescriptor* desc = findSvcDescriptor(svcId);
    switch (svcId) {
        case 0x01:
            logInfo("SVC", "svcSetHeapSize");
            return 0ULL;
        case 0x08:
            logInfo("SVC", "svcSetThreadPriority");
            return 0ULL;
        case 0x0A:
            logInfo("SVC", "svcSleepThread");
            g_fakeTickCounter += 19200ULL;
            return 0ULL;
        case 0x18:
            logInfo("SVC", "svcWaitSynchronization");
            return 0ULL;
        case 0x1E:
            g_fakeTickCounter += 1024ULL;
            return g_fakeTickCounter;
        case 0x26:
            logInfo("SVC", "svcSendSyncRequest");
            return 0ULL;
        default:
            (void)arg1;
            if (desc && desc->name) {
                logWarn("SVC", std::string("SVC stub: ") + desc->name);
            } else {
                logWarn("SVC", "SVC nao mapeada");
            }
            return 0ULL;
    }
}

uint64_t getSvcCallCounter(uint16_t svcId) {
    auto it = g_svcCounts.find(svcId);
    return (it == g_svcCounts.end()) ? 0ULL : it->second;
}
