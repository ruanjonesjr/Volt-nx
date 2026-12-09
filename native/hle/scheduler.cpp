#include "scheduler.h"
#include "logger.h"
#include <sstream>

HleScheduler::HleScheduler() {
    spawnThread("MainThread", 0x00000000ULL, 32);
    spawnThread("GpuThread",  0x00200000ULL, 24);
    spawnThread("AudioThread",0x00400000ULL, 16);
}

uint32_t HleScheduler::spawnThread(const std::string& name, uint64_t entryPc, int priority) {
    uint32_t id = static_cast<uint32_t>(threads_.size() + 1);
    threads_.push_back(EmulatedThread{id, name, entryPc, priority, ThreadState::Ready, 0});
    return id;
}

void HleScheduler::tick(uint64_t deltaTicks) {
    ticks_ += deltaTicks;
    if (threads_.empty()) return;

    for (auto& t : threads_) {
        if (t.state == ThreadState::Running) {
            t.state = ThreadState::Ready;
        }
    }

    currentIndex_ = (currentIndex_ + 1) % threads_.size();
    threads_[currentIndex_].state = ThreadState::Running;
    threads_[currentIndex_].slicesRan += deltaTicks;
}

std::string HleScheduler::activeThreadName() const {
    if (threads_.empty()) return "None";
    return threads_[currentIndex_].name;
}

std::string HleScheduler::summary() const {
    std::ostringstream oss;
    oss << "threads=" << threads_.size()
        << " | active=" << activeThreadName()
        << " | ticks=" << ticks_;
    return oss.str();
}
