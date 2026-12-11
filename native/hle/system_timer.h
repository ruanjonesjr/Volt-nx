#pragma once
#include <cstdint>
#include <string>

class SystemTimer {
public:
    static constexpr uint64_t SWITCH_TICK_HZ = 19200000ULL; // 19.2 MHz

    void reset(uint64_t startTick = 0ULL);
    uint64_t advanceTicks(uint64_t deltaTicks);
    uint64_t advanceFrames(uint64_t frames, uint64_t fps = 60ULL);
    uint64_t ticks() const { return ticks_; }
    uint64_t elapsedMs() const;
    std::string summary() const;

private:
    uint64_t ticks_ = 0ULL;
};
