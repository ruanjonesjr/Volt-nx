#include "svc_dispatcher.h"
#include "cpu_context.h"
#include "gpu_cmd_parser.h"
#include "gpu_cmd_queue.h"
#include "gpu_state.h"
#include "hid_input.h"
#include "memory.h"
#include "nso_loader.h"
#include "service_manager.h"
#include "scheduler.h"
#include "system_timer.h"
#include "vfs_archive.h"
#include <algorithm>
#include <limits>
#include <string>
#include <vector>

namespace {
constexpr uint32_t SVC_RESULT_OK        = 0U;
constexpr uint32_t SVC_RESULT_NOT_FOUND = 0xE01U;
constexpr uint32_t SVC_RESULT_MEM_FAULT = 0xE02U;
constexpr uint32_t SVC_RESULT_UNHANDLED = 0xE03U;
constexpr uint32_t SVC_RESULT_GPU_ERR   = 0xE04U;
constexpr uint32_t SVC_RESULT_VFS_ERR   = 0xE05U;
constexpr uint32_t SVC_RESULT_TMR_ERR   = 0xE06U;

uint64_t packStick(int32_t x, int32_t y) {
    uint32_t ux = static_cast<uint32_t>(x);
    uint32_t uy = static_cast<uint32_t>(y);
    return (static_cast<uint64_t>(uy) << 32) | static_cast<uint64_t>(ux);
}

bool readGuestCString(const Memory& mem, uint64_t addr, size_t maxLen, std::string& out) {
    if (maxLen == 0U) return false;
    std::vector<uint8_t> raw(maxLen, 0U);
    size_t read = mem.readBytes(addr, raw.data(), maxLen);
    if (read == 0U) return false;
    out.clear();
    out.reserve(read);
    for (size_t i = 0; i < read; ++i) {
        if (raw[i] == 0U) break;
        out.push_back(static_cast<char>(raw[i]));
    }
    return !out.empty();
}
} // namespace

SvcDispatcher::SvcDispatcher(ServiceManager& services,
                             HidInput& hid,
                             Memory& mem,
                             SystemTimer* timer,
                             GpuCmdQueue* gpuQueue,
                             GpuState* gpuState,
                             const VfsArchive* vfs,
                             HleScheduler* scheduler)
    : services_(services),
      hid_(hid),
      mem_(mem),
      timer_(timer),
      gpuQueue_(gpuQueue),
      gpuState_(gpuState),
      vfs_(vfs),
      scheduler_(scheduler) {}

SvcDispatchOutcome SvcDispatcher::dispatch(uint16_t svcImm, CpuContext& cpu) const {
    SvcDispatchOutcome out{};

    switch (svcImm) {
        case SVC_QUERY_SERVICE_PORT: {
            uint64_t nameAddr = cpu.getX(0);
            size_t maxLen = static_cast<size_t>(std::min<uint64_t>(cpu.getX(1), 128ULL));
            std::string name;
            if (!readGuestCString(mem_, nameAddr, maxLen, name)) {
                cpu.setX(0, SVC_RESULT_MEM_FAULT);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_MEM_FAULT;
                return out;
            }

            uint32_t port = services_.getPort(name);
            if (port == 0U) {
                cpu.setX(0, SVC_RESULT_NOT_FOUND);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_NOT_FOUND;
                return out;
            }

            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, static_cast<uint64_t>(port));
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_GET_HID_STATE: {
            AnalogStick l = hid_.leftStick();
            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, hid_.buttons());
            cpu.setX(2, packStick(l.x, l.y));
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_SET_HID_BUTTONS: {
            hid_.setButtons(cpu.getX(0));
            cpu.setX(0, SVC_RESULT_OK);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_GET_SYSTEM_TICK: {
            uint64_t ticks = timer_ ? timer_->ticks() : 0ULL;
            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, ticks);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_SUBMIT_GPU_PUSHBUFFER: {
            uint64_t pbAddr = cpu.getX(0);
            uint64_t pbSize = cpu.getX(1);

            // Validate guest address range and packet alignment before queueing.
            if (gpuQueue_ == nullptr || gpuState_ == nullptr || pbAddr == 0ULL ||
                pbSize == 0ULL || (pbSize & 3ULL) != 0ULL ||
                pbSize > GpuCmdQueue::kMaxPushbufferBytes ||
                !mem_.inBounds(pbAddr, static_cast<size_t>(pbSize))) {
                cpu.setX(0, SVC_RESULT_GPU_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_GPU_ERR;
                return out;
            }

            if (!gpuQueue_->submit(pbAddr, pbSize)) {
                cpu.setX(0, SVC_RESULT_GPU_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_GPU_ERR;
                return out;
            }
            GpuSubmission sub{};
            bool submitted = false;
            if (gpuQueue_->pop(sub)) {
                // Maxwell packets are decoded transactionally: unsupported methods
                // cannot leave half-applied register state in the active GPU context.
                GpuState stagedGpu(*gpuState_);
                Maxwell3DProcessor stagedMaxwell(maxwell_);
                if (stagedMaxwell.submit(mem_, sub.addr, sub.sizeBytes, stagedGpu)) {
                    *gpuState_ = stagedGpu;
                    maxwell_ = stagedMaxwell;
                    submitted = true;
                } else {
                    // Retain the small project test protocol while native Maxwell
                    // method decoding is brought up incrementally.
                    submitted = processGpuPushbuffer(mem_, sub.addr, sub.sizeBytes, *gpuState_);
                }
            }
            if (!submitted) {
                cpu.setX(0, SVC_RESULT_GPU_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_GPU_ERR;
                return out;
            }

            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, static_cast<uint64_t>(sub.fenceId));
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_VFS_READ_FILE: {
            uint64_t pathAddr = cpu.getX(0);
            size_t maxLen = static_cast<size_t>(std::min<uint64_t>(cpu.getX(1), 128ULL));
            uint64_t dstAddr = cpu.getX(2);

            std::string path;
            if (vfs_ == nullptr || !readGuestCString(mem_, pathAddr, maxLen, path)) {
                cpu.setX(0, SVC_RESULT_VFS_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_VFS_ERR;
                return out;
            }

            std::vector<uint8_t> data;
            if (!vfs_->readFile(path, data)) {
                cpu.setX(0, SVC_RESULT_VFS_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_VFS_ERR;
                return out;
            }

            size_t written = data.empty() ? 0U : mem_.writeBytes(dstAddr, data.data(), data.size());
            if (!data.empty() && written != data.size()) {
                cpu.setX(0, SVC_RESULT_VFS_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_VFS_ERR;
                return out;
            }

            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, static_cast<uint64_t>(data.size()));
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_MAP_NSO_FROM_VFS: {
            uint64_t pathAddr = cpu.getX(0);
            size_t maxLen = static_cast<size_t>(std::min<uint64_t>(cpu.getX(1), 128ULL));
            uint64_t baseAddr = cpu.getX(2);

            std::string path;
            std::vector<uint8_t> nsoBytes;
            if (vfs_ == nullptr || !readGuestCString(mem_, pathAddr, maxLen, path) || !vfs_->readFile(path, nsoBytes)) {
                cpu.setX(0, SVC_RESULT_VFS_ERR);
                out.handled = true;
                out.resultCode = SVC_RESULT_VFS_ERR;
                return out;
            }

            if (!NsoLoader::mapIntoMemory(nsoBytes, baseAddr, mem_, nullptr)) {
                cpu.setX(0, SVC_RESULT_MEM_FAULT);
                out.handled = true;
                out.resultCode = SVC_RESULT_MEM_FAULT;
                return out;
            }

            cpu.setX(0, SVC_RESULT_OK);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_ADVANCE_FRAMES: {
            uint64_t frames = cpu.getX(0);
            uint64_t fps = cpu.getX(1);
            if (timer_ == nullptr || fps == 0ULL) {
                cpu.setX(0, SVC_RESULT_TMR_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_TMR_ERR;
                return out;
            }

            uint64_t total = timer_->advanceFrames(frames, fps);
            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, total);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_VFS_EXISTS: {
            uint64_t pathAddr = cpu.getX(0);
            size_t maxLen = static_cast<size_t>(std::min<uint64_t>(cpu.getX(1), 128ULL));

            std::string path;
            if (vfs_ == nullptr || !readGuestCString(mem_, pathAddr, maxLen, path)) {
                cpu.setX(0, SVC_RESULT_VFS_ERR);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_VFS_ERR;
                return out;
            }

            uint64_t existsFlag = vfs_->exists(path) ? 1ULL : 0ULL;
            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, existsFlag);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_CREATE_THREAD: {
            const uint64_t entryPc = cpu.getX(1);
            const uint64_t argument = cpu.getX(2);
            const uint64_t stackTop = cpu.getX(3);
            const int priority = static_cast<int>(std::min<uint64_t>(cpu.getX(4), 63ULL));
            if (scheduler_ == nullptr || entryPc == 0ULL || stackTop == 0ULL) {
                cpu.setX(0, SVC_RESULT_UNHANDLED);
                cpu.setX(1, 0ULL);
                out.handled = false;
                out.resultCode = SVC_RESULT_UNHANDLED;
                return out;
            }
            CpuContext child;
            child.reset(entryPc, stackTop);
            child.setX(0, argument);
            const uint32_t handle = scheduler_->spawnThread("guest-thread-" +
                std::to_string(scheduler_->threadCount() + 1U), child, priority);
            if (handle == 0U) {
                cpu.setX(0, SVC_RESULT_MEM_FAULT);
                cpu.setX(1, 0ULL);
                out.handled = true;
                out.resultCode = SVC_RESULT_MEM_FAULT;
                return out;
            }
            cpu.setX(0, SVC_RESULT_OK);
            cpu.setX(1, handle);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_START_THREAD: {
            const uint32_t handle = static_cast<uint32_t>(cpu.getX(0));
            if (scheduler_ == nullptr || !scheduler_->startThread(handle)) {
                cpu.setX(0, SVC_RESULT_NOT_FOUND);
                out.handled = true;
                out.resultCode = SVC_RESULT_NOT_FOUND;
                return out;
            }
            cpu.setX(0, SVC_RESULT_OK);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        // Address-space remapping and synchronization objects remain unsupported.
        case SVC_SET_MEMORY_ATTRIBUTE:
        case SVC_MAP_MEMORY:
        case SVC_QUERY_MEMORY:
        case SVC_WAIT_SYNCHRONIZATION: {
            cpu.setX(0, SVC_RESULT_UNHANDLED);
            out.handled = false;
            out.resultCode = SVC_RESULT_UNHANDLED;
            return out;
        }

        case SVC_SET_HEAP_SIZE: {
            constexpr uint64_t kHeapBase = 0x00A00000ULL;
            const uint64_t outAddr = cpu.getX(0);
            const uint64_t reqSize = cpu.getX(1);
            if (reqSize == 0ULL || reqSize > std::numeric_limits<size_t>::max() ||
                !mem_.isRegionAvailable(kHeapBase, static_cast<size_t>(reqSize)) ||
                !mem_.inBounds(outAddr, sizeof(uint64_t))) {
                cpu.setX(0, SVC_RESULT_MEM_FAULT);
                out.handled = true;
                out.resultCode = SVC_RESULT_MEM_FAULT;
                return out;
            }

            // Write the base address to the guest output pointer (little-endian).
            uint8_t resultBytes[8]{};
            for (size_t i = 0; i < sizeof(resultBytes); ++i)
                resultBytes[i] = static_cast<uint8_t>(kHeapBase >> (i * 8U));
            if (mem_.writeBytes(outAddr, resultBytes, sizeof(resultBytes)) != sizeof(resultBytes)) {
                cpu.setX(0, SVC_RESULT_MEM_FAULT);
                out.handled = true;
                out.resultCode = SVC_RESULT_MEM_FAULT;
                return out;
            }
            mem_.mapRegion(kHeapBase, static_cast<size_t>(reqSize), "guest_heap", false);
            cpu.setX(0, SVC_RESULT_OK);
            out.handled = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        case SVC_EXIT_THREAD: {
            cpu.setX(0, SVC_RESULT_OK);
            out.handled = true;
            out.shouldStop = true;
            out.resultCode = SVC_RESULT_OK;
            return out;
        }

        default: {
            // Never expose an unsupported SVC as success to guest code.
            cpu.setX(0, SVC_RESULT_UNHANDLED);
            out.handled = false;
            out.shouldStop = false;
            out.resultCode = SVC_RESULT_UNHANDLED;
            return out;
        }
    }
}
