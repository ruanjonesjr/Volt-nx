#pragma once
#include <cstdint>

class CpuContext;
class GpuCmdQueue;
class GpuState;
class HidInput;
class Memory;
class ServiceManager;
class SystemTimer;
class VfsArchive;

// Codigos SVC do core HLE do VOLT-NX:
// 0x01: QueryServicePort(nameAddr in X0, maxLen in X1) -> status in X0, portHandle in X1
// 0x02: GetHidState() -> status in X0, buttons in X1, packedSticks in X2
// 0x03: SetHidButtons(buttonsMask in X0) -> status in X0
// 0x04: GetSystemTick() -> status in X0, ticks in X1
// 0x05: SubmitGpuPushbuffer(addr in X0, sizeBytes in X1) -> status in X0, fenceId in X1
// 0x06: VfsReadFile(pathAddr in X0, maxLen in X1, dstAddr in X2) -> status in X0, bytesRead in X1
// 0x07: MapNsoFromVfs(pathAddr in X0, maxLen in X1, baseAddr in X2) -> status in X0
// 0x08: AdvanceFrames(frames in X0, fps in X1) -> status in X0, totalTicks in X1
// 0x09: VfsExists(pathAddr in X0, maxLen in X1) -> status in X0, exists(0/1) in X1
// 0x18: Exit / Breakpoint signal -> status in X0 (0)
enum SvcCode : uint16_t {
    SVC_QUERY_SERVICE_PORT     = 0x01U,
    SVC_GET_HID_STATE          = 0x02U,
    SVC_SET_HID_BUTTONS        = 0x03U,
    SVC_GET_SYSTEM_TICK        = 0x04U,
    SVC_SUBMIT_GPU_PUSHBUFFER  = 0x05U,
    SVC_VFS_READ_FILE          = 0x06U,
    SVC_MAP_NSO_FROM_VFS       = 0x07U,
    SVC_ADVANCE_FRAMES         = 0x08U,
    SVC_VFS_EXISTS             = 0x09U,
    SVC_EXIT_THREAD            = 0x18U
};

struct SvcDispatchOutcome {
    bool handled = false;
    bool shouldStop = false;
    uint32_t resultCode = 0U;
};

class SvcDispatcher {
public:
    SvcDispatcher(ServiceManager& services,
                  HidInput& hid,
                  Memory& mem,
                  SystemTimer* timer = nullptr,
                  GpuCmdQueue* gpuQueue = nullptr,
                  GpuState* gpuState = nullptr,
                  const VfsArchive* vfs = nullptr);

    SvcDispatchOutcome dispatch(uint16_t svcImm, CpuContext& cpu) const;

private:
    ServiceManager& services_;
    HidInput& hid_;
    Memory& mem_;
    SystemTimer* timer_ = nullptr;
    GpuCmdQueue* gpuQueue_ = nullptr;
    GpuState* gpuState_ = nullptr;
    const VfsArchive* vfs_ = nullptr;
};
