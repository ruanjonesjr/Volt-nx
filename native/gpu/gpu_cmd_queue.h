#pragma once
#include <cstdint>
#include <deque>
#include <vector>

struct GpuSubmission {
    uint64_t addr = 0ULL;
    uint64_t sizeBytes = 0ULL;
    uint32_t fenceId = 0U;
};

class GpuCmdQueue {
public:
    // Hard limits prevent malformed guests from exhausting host memory.\n    static constexpr size_t kMaxPending = 64U;\n    static constexpr uint64_t kMaxPushbufferBytes = 4ULL * 1024ULL * 1024ULL;\n    bool submit(uint64_t addr, uint64_t sizeBytes);
    bool hasPending() const { return !queue_.empty(); }
    size_t pendingCount() const { return queue_.size(); }
    bool pop(GpuSubmission& out);
    uint32_t lastSubmittedFence() const { return nextFence_ > 0 ? nextFence_ - 1 : 0U; }

private:
    std::deque<GpuSubmission> queue_;
    uint32_t nextFence_ = 1U;
};
