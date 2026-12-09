#include "gpu_cmd_queue.h"

void GpuCmdQueue::submit(uint64_t addr, uint64_t sizeBytes) {
    queue_.push_back(GpuSubmission{addr, sizeBytes, nextFence_++});
}

bool GpuCmdQueue::pop(GpuSubmission& out) {
    if (queue_.empty()) return false;
    out = queue_.front();
    queue_.pop_front();
    return true;
}
