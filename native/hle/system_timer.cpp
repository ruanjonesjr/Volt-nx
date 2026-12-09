#include "system_timer.h"
#include <sstream>

void SystemTimer::reset(uint64_t startTick) {
    ticks_ = startTick;
}

uint64_t SystemTimer::advanceFrames(uint64_t frames, uint64_t fps) {
    uint64_t safeFps = (fps == 0ULL) ? 60ULL : fps;
    uint64_t delta = (frames * SWITCH_TICK_HZ) / safeFps;
    ticks_ += delta;
    return ticks_;
}

uint64_t SystemTimer::elapsedMs() const {
    return (ticks_ * 1000ULL) / SWITCH_TICK_HZ;
}

std::string SystemTimer::summary() const {
    std::ostringstream oss;
    oss << "Timer ticks=" << ticks_ << " (" << elapsedMs() << " ms)";
    return oss.str();
}
