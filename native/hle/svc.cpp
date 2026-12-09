#include "svc.h"
#include "logger.h"
#include <iomanip>
#include <sstream>

uint64_t handleSvc(uint16_t svcId, uint64_t arg0) {
    std::ostringstream oss;
    oss << "SVC 0x" << std::hex << svcId << " (CreateMemoryBlock) arg0=0x" << arg0 << std::dec;
    logInfo("HLE/SVC", oss.str());
    return 0x01000000ULL | (arg0 & 0xFFFFFULL);
}
