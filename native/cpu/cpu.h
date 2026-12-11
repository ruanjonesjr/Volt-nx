#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

class Memory;

struct Cpu {
    uint64_t pc = 0;
    uint64_t sp = 0x00800000;
    std::array<uint64_t, 31> x{};
    uint64_t lastSvcImm = 0;
    uint64_t lastSvcArg = 0;
    uint64_t svcCount = 0;
    bool flagZ = false;
    bool flagN = false;
    bool flagC = false;
    bool flagV = false;
    bool hlt = false;
    uint64_t instructionsExecuted = 0;

    void reset();
    void initGuestEnvironment(uint64_t entryPc, uint64_t stackTop, uint64_t tlsAddr = 0x00900000ULL);
    bool step(Memory& mem);
    size_t run(Memory& mem, uint64_t entryPoint, size_t maxSteps = 1000);
    void dumpRegisters() const;
};
