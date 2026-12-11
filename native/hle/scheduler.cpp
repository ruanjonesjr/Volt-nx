#include "scheduler.h"
#include <algorithm>
#include <sstream>

uint32_t HleScheduler::spawnThread(const std::string& name, uint64_t entryPc, int priority) {
    if (name.empty() || entryPc == 0ULL || (!threads_.empty() && threads_.back().id == UINT32_MAX)) return 0U;
    const uint32_t id = threads_.empty() ? 1U : threads_.back().id + 1U;
    threads_.push_back(EmulatedThread{id, name, entryPc,
        std::clamp(priority, 0, 63), ThreadState::Created, 0});
    return id;
}

const EmulatedThread* HleScheduler::findThread(uint32_t id) const {
    const auto it = std::find_if(threads_.begin(), threads_.end(),
        [id](const EmulatedThread& t) { return t.id == id; });
    return it == threads_.end() ? nullptr : &*it;
}

bool HleScheduler::startThread(uint32_t id) {
    auto it = std::find_if(threads_.begin(), threads_.end(),
        [id](const EmulatedThread& t) { return t.id == id; });
    if (it == threads_.end() || it->state != ThreadState::Created) return false;
    it->state = ThreadState::Ready;
    return true;
}

bool HleScheduler::setWaiting(uint32_t id, bool waiting) {
    auto it = std::find_if(threads_.begin(), threads_.end(),
        [id](const EmulatedThread& t) { return t.id == id; });
    if (it == threads_.end() || it->state == ThreadState::Created || it->state == ThreadState::Terminated) return false;
    if (it->state == ThreadState::Running) it->state = ThreadState::Ready;
    it->state = waiting ? ThreadState::Waiting : ThreadState::Ready;
    return true;
}

bool HleScheduler::terminateThread(uint32_t id) {
    auto it = std::find_if(threads_.begin(), threads_.end(),
        [id](const EmulatedThread& t) { return t.id == id; });
    if (it == threads_.end()) return false;
    it->state = ThreadState::Terminated;
    return true;
}

void HleScheduler::tick(uint64_t deltaTicks) {
    ticks_ += deltaTicks;
    for (auto& thread : threads_)
        if (thread.state == ThreadState::Running) thread.state = ThreadState::Ready;

    // Lower numeric priority wins. Rotate among equal-priority ready threads.
    if (threads_.empty()) return;
    size_t selected = threads_.size();
    int bestPriority = 64;
    for (size_t offset = 1; offset <= threads_.size(); ++offset) {
        const size_t i = (currentIndex_ + offset) % threads_.size();
        const auto& candidate = threads_[i];
        if (candidate.state != ThreadState::Ready) continue;
        if (candidate.priority < bestPriority) {
            bestPriority = candidate.priority;
            selected = i;
        }
    }
    if (selected == threads_.size()) return;
    currentIndex_ = selected;
    threads_[selected].state = ThreadState::Running;
    ++threads_[selected].slicesRan;
}

uint32_t HleScheduler::activeThreadId() const {
    if (threads_.empty() || threads_[currentIndex_].state != ThreadState::Running) return 0U;
    return threads_[currentIndex_].id;
}

std::string HleScheduler::activeThreadName() const {
    const uint32_t id = activeThreadId();
    const auto* thread = findThread(id);
    return thread ? thread->name : "None";
}

std::string HleScheduler::summary() const {
    std::ostringstream oss;
    oss << "threads=" << threads_.size()
        << " | active=" << activeThreadName()
        << " | ticks=" << ticks_;
    return oss.str();
}