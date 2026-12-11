#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

struct NzcvFlags {
    bool n = false;
    bool z = false;
    bool c = false;
    bool v = false;
};

struct CpuContext {
    std::array<uint64_t, 31> x{};
    uint64_t sp_reg = 0ULL;
    uint64_t pc_reg = 0ULL;
    uint64_t pstate = 0ULL;
    bool halted = false;
    NzcvFlags flags{};
    uint64_t instructions = 0ULL;

    void reset() {
        x.fill(0ULL);
        sp_reg = 0ULL;
        pc_reg = 0ULL;
        pstate = 0ULL;
        halted = false;
        flags = NzcvFlags{};
        instructions = 0ULL;
    }

    void reset(uint64_t entryPc, uint64_t stackTop) {
        reset();
        pc_reg = entryPc;
        sp_reg = stackTop;
    }

    uint64_t getX(size_t idx) const {
        return (idx < x.size()) ? x[idx] : 0ULL;
    }

    void setX(size_t idx, uint64_t val) {
        if (idx < x.size()) {
            x[idx] = val;
        }
    }

    void setPc(uint64_t newPc) { pc_reg = newPc; }
    uint64_t getPc() const { return pc_reg; }
    uint64_t pc() const { return pc_reg; }
    void advancePc(uint64_t delta) { pc_reg += delta; }

    void setSp(uint64_t newSp) { sp_reg = newSp; }
    uint64_t getSp() const { return sp_reg; }
    uint64_t sp() const { return sp_reg; }

    NzcvFlags& nzcv() { return flags; }
    const NzcvFlags& nzcv() const { return flags; }

    void recordInstruction() { ++instructions; }
    uint64_t executedInstructions() const { return instructions; }
};
