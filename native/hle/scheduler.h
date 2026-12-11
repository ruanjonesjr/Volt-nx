#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum class ThreadState { Created, Ready, Running, Waiting, Terminated };

struct EmulatedThread {
    uint32_t id = 0;
    std::string name;
    uint64_t entryPc = 0;
    int priority = 32;
    ThreadState state = ThreadState::Ready;
    uint64_t slicesRan = 0;
};

class HleScheduler {
public:
    HleScheduler() = default;

    uint32_t spawnThread(const std::string& name, uint64_t entryPc, int priority = 32);
    bool startThread(uint32_t id);
    bool setWaiting(uint32_t id, bool waiting);
    bool terminateThread(uint32_t id);
    void tick(uint64_t deltaTicks = 1);

    const EmulatedThread* findThread(uint32_t id) const;
    uint32_t activeThreadId() const;
    uint64_t totalTicks() const { return ticks_; }
    size_t threadCount() const { return threads_.size(); }
    std::string activeThreadName() const;
    std::string summary() const;

private:
    std::vector<EmulatedThread> threads_;
    size_t currentIndex_ = 0;
    uint64_t ticks_ = 0;
};