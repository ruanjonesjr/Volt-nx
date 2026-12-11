#include "gpu_cmd_queue.h"

bool GpuCmdQueue::submit(uint64_t addr, uint64_t sizeBytes) {
    if (addr == 0ULL || sizeBytes == 0ULL || (sizeBytes & 3ULL) != 0ULL ||
        sizeBytes > kMaxPushbufferBytes || queue_.size() >= kMaxPending || nextFence_ == 0U)
        return false;
    queue_.push_back(GpuSubmission{addr, sizeBytes, nextFence_++});
    return true;
}

bool GpuCmdQueue::pop(GpuSubmission& out) {
    if (queue_.empty()) return false;
    out = queue_.front();
    queue_.pop_front();
    return true;
}
