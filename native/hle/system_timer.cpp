#include "system_timer.h"
#include <sstream>

void SystemTimer::reset(uint64_t startTick) {
    ticks_ = startTick;
}

uint64_t SystemTimer::advanceTicks(uint64_t deltaTicks) {
    ticks_ += deltaTicks;
    return ticks_;
}

uint64_t SystemTimer::advanceFrames(uint64_t frames, uint64_t fps) {
    const uint64_t safeFps = (fps == 0ULL) ? 60ULL : fps;
    const uint64_t wholeSeconds = frames / safeFps;
    const uint64_t remFrames = frames % safeFps;
    const uint64_t delta = (wholeSeconds * SWITCH_TICK_HZ) + ((remFrames * SWITCH_TICK_HZ) / safeFps);
    ticks_ += delta;
    return ticks_;
}

uint64_t SystemTimer::elapsedMs() const {
    const uint64_t wholeSec = ticks_ / SWITCH_TICK_HZ;
    const uint64_t remTicks = ticks_ % SWITCH_TICK_HZ;
    return (wholeSec * 1000ULL) + ((remTicks * 1000ULL) / SWITCH_TICK_HZ);
}

std::string SystemTimer::summary() const {
    std::ostringstream oss;
    oss << "Timer ticks=" << ticks_ << " (" << elapsedMs() << " ms)";
    return oss.str();
}
