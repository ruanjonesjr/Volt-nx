#pragma once
#include <array>
#include <cstdint>

struct CpuContext {
    std::array<uint64_t, 31> x{};
    uint64_t sp = 0ULL;
    uint64_t pc = 0ULL;
    uint64_t pstate = 0ULL;
    bool halted = false;

    void reset() {
        x.fill(0ULL);
        sp = 0ULL;
        pc = 0ULL;
        pstate = 0ULL;
        halted = false;
    }

    uint64_t getX(size_t idx) const {
        return (idx < x.size()) ? x[idx] : 0ULL;
    }

    void setX(size_t idx, uint64_t val) {
        if (idx < x.size()) {
            x[idx] = val;
        }
    }

    void setPc(uint64_t newPc) { pc = newPc; }
    uint64_t getPc() const { return pc; }

    void setSp(uint64_t newSp) { sp = newSp; }
    uint64_t getSp() const { return sp; }
};
