#include "scheduler.h"
#include <algorithm>
#include <sstream>

uint32_t HleScheduler::spawnThread(const std::string& name, uint64_t entryPc, int priority) {
    CpuContext context;
    context.reset(entryPc, 0);
    return spawnThread(name, context, priority);
}

uint32_t HleScheduler::spawnThread(const std::string& name, const CpuContext& initialContext, int priority) {
    if (name.empty() || initialContext.getPc() == 0ULL ||
        (!threads_.empty() && threads_.back().id == UINT32_MAX)) return 0U;
    const uint32_t id = threads_.empty() ? 1U : threads_.back().id + 1U;
    EmulatedThread thread{};
    thread.id = id;
    thread.name = name;
    thread.entryPc = initialContext.getPc();
    thread.priority = std::clamp(priority, 0, 63);
    thread.state = ThreadState::Created;
    thread.context = initialContext;
    threads_.push_back(std::move(thread));
    return id;
}

const EmulatedThread* HleScheduler::findThread(uint32_t id) const {
    const auto it = std::find_if(threads_.begin(), threads_.end(),
        [id](const EmulatedThread& t) { return t.id == id; });
    return it == threads_.end() ? nullptr : &*it;
}

EmulatedThread* HleScheduler::findThread(uint32_t id) {
    const auto it = std::find_if(threads_.begin(), threads_.end(),
        [id](const EmulatedThread& t) { return t.id == id; });
    return it == threads_.end() ? nullptr : &*it;
}

bool HleScheduler::startThread(uint32_t id) {
    auto* thread = findThread(id);
    if (thread == nullptr || thread->state != ThreadState::Created) return false;
    thread->state = ThreadState::Ready;
    return true;
}

bool HleScheduler::setWaiting(uint32_t id, bool waiting) {
    auto* thread = findThread(id);
    if (thread == nullptr || thread->state == ThreadState::Created ||
        thread->state == ThreadState::Terminated) return false;
    thread->state = waiting ? ThreadState::Waiting : ThreadState::Ready;
    return true;
}

bool HleScheduler::terminateThread(uint32_t id) {
    auto* thread = findThread(id);
    if (thread == nullptr || thread->state == ThreadState::Terminated) return false;
    thread->state = ThreadState::Terminated;
    return true;
}

void HleScheduler::tick(uint64_t deltaTicks) {
    ticks_ += deltaTicks;
    for (auto& thread : threads_)
        if (thread.state == ThreadState::Running) thread.state = ThreadState::Ready;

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

CpuContext* HleScheduler::activeContext() {
    if (threads_.empty() || currentIndex_ >= threads_.size() ||
        threads_[currentIndex_].state != ThreadState::Running) return nullptr;
    return &threads_[currentIndex_].context;
}

const CpuContext* HleScheduler::activeContext() const {
    if (threads_.empty() || currentIndex_ >= threads_.size() ||
        threads_[currentIndex_].state != ThreadState::Running) return nullptr;
    return &threads_[currentIndex_].context;
}

uint32_t HleScheduler::activeThreadId() const {
    if (threads_.empty() || currentIndex_ >= threads_.size() ||
        threads_[currentIndex_].state != ThreadState::Running) return 0U;
    return threads_[currentIndex_].id;
}

std::string HleScheduler::activeThreadName() const {
    const auto* thread = findThread(activeThreadId());
    return thread ? thread->name : "None";
}

std::string HleScheduler::summary() const {
    std::ostringstream oss;
    oss << "threads=" << threads_.size()
        << " | active=" << activeThreadName()
        << " | ticks=" << ticks_;
    return oss.str();
}
