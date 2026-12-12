#include "volt_game_runner.h"
#include "volt_touch_input.h"
#include "aarch64_decoder.h"
#include "aarch64_runner.h"
#include "cpu.h"
#include "cpu_context.h"
#include "emulator_diagnostics.h"
#include "emulator_loop.h"
#include "gpu_cmd_queue.h"
#include "gpu_state.h"
#include "hid_input.h"
#include "memory.h"
#include "rom_loader.h"
#include "service_manager.h"
#include "svc_dispatcher.h"
#include "system_timer.h"
#include "vfs_archive.h"
#include "vk_context.h"
#include <android/log.h>
#include <android/native_window.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#define VOLT_LOG_TAG "VOLT_RUNNER"
#define VOLT_LOGI(...) __android_log_print(ANDROID_LOG_INFO, VOLT_LOG_TAG, __VA_ARGS__)
#define VOLT_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, VOLT_LOG_TAG, __VA_ARGS__)

namespace {
std::atomic<bool> g_running{false};
std::atomic<uint64_t> g_frameCount{0};
std::mutex g_stateMutex;
std::string g_romPath;
std::string g_status = "Aguardando ROM";
ANativeWindow* g_window = nullptr;
std::thread g_worker;

constexpr uint64_t kRomLoadBaseAddr = 0x00100000ULL;
constexpr uint64_t kDefaultStackAddr = 0x00800000ULL;
constexpr uint64_t kStepsPerTick = 4000ULL;
constexpr uint64_t kTicksPerStep = 10ULL;

uint64_t toHidButtonMask(uint32_t mask) {
    uint64_t out = 0;
    if (mask & VOLT_BTN_A) out |= HID_BTN_A;
    if (mask & VOLT_BTN_B) out |= HID_BTN_B;
    if (mask & VOLT_BTN_X) out |= HID_BTN_X;
    if (mask & VOLT_BTN_Y) out |= HID_BTN_Y;
    if (mask & VOLT_BTN_L) out |= HID_BTN_L;
    if (mask & VOLT_BTN_R) out |= HID_BTN_R;
    if (mask & VOLT_BTN_ZL) out |= HID_BTN_ZL;
    if (mask & VOLT_BTN_ZR) out |= HID_BTN_ZR;
    if (mask & VOLT_BTN_PLUS) out |= HID_BTN_PLUS;
    if (mask & VOLT_BTN_MINUS) out |= HID_BTN_MINUS;
    if (mask & VOLT_BTN_DPAD_LEFT) out |= HID_BTN_LEFT;
    if (mask & VOLT_BTN_DPAD_UP) out |= HID_BTN_UP;
    if (mask & VOLT_BTN_DPAD_RIGHT) out |= HID_BTN_RIGHT;
    if (mask & VOLT_BTN_DPAD_DOWN) out |= HID_BTN_DOWN;
    return out;
}

int32_t toStickAxis(float value) {
    if (!std::isfinite(value)) return 0;
    if (value < -1.0f) value = -1.0f;
    if (value > 1.0f) value = 1.0f;
    return static_cast<int32_t>(value * 32767.0f);
}

const char* stopReasonName(EmulatorStopReason reason) {
    switch (reason) {
        case EmulatorStopReason::BudgetExhausted: return "BudgetExhausted";
        case EmulatorStopReason::ExitedByGuest: return "ExitedByGuest";
        case EmulatorStopReason::UnhandledSvc: return "UnhandledSvc";
        case EmulatorStopReason::InvalidInstruction: return "InvalidInstruction";
        case EmulatorStopReason::MemoryFault: return "MemoryFault";
        default: return "Unknown";
    }
}

void setStatusSafe(const std::string& s) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_status = s;
}

void drawSurfaceFrame(ANativeWindow* win, uint64_t frame, const VoltTouchState& input, bool guestHalted) {
    if (!win) return;
    if (ANativeWindow_setBuffersGeometry(win, 0, 0, WINDOW_FORMAT_RGBA_8888) != 0) return;
    ANativeWindow_Buffer buf{};
    if (ANativeWindow_lock(win, &buf, nullptr) != 0 || !buf.bits) return;
    const uint8_t r = static_cast<uint8_t>(guestHalted ? 190 : ((frame * 3) % 180 + 30));
    const uint8_t g = static_cast<uint8_t>(input.buttonsMask ? 210 : 85);
    const uint8_t b = static_cast<uint8_t>(130 + static_cast<int>(input.leftStickX * 80.0f));
    const uint32_t pixel = (0xFFu << 24) | (static_cast<uint32_t>(b) << 16) |
                           (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);
    uint8_t* row = static_cast<uint8_t*>(buf.bits);
    for (int y = 0; y < buf.height; ++y) {
        uint32_t* line = reinterpret_cast<uint32_t*>(row);
        for (int x = 0; x < buf.width; ++x) line[x] = pixel;
        row += buf.stride * 4;
    }
    ANativeWindow_unlockAndPost(win);
}

void runnerLoop() {
    std::string currentRom;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        currentRom = g_romPath;
    }
    if (currentRom.empty()) {
        setStatusSafe("ERRO: Caminho de ROM vazio");
        g_running.store(false);
        return;
    }

    RomInfo rom = inspectRomFile(currentRom);
    if (!rom.ok) {
        setStatusSafe("ERRO: Falha ao abrir/inspecionar ROM em " + currentRom);
        g_running.store(false);
        VOLT_LOGE("Falha ao inspecionar ROM: %s", currentRom.c_str());
        return;
    }

    Memory mem(16ULL * 1024ULL * 1024ULL);
    mem.mapRegion(kRomLoadBaseAddr, 4ULL * 1024ULL * 1024ULL, "rom_exec", true);
    mem.mapRegion(kDefaultStackAddr - 0x10000ULL, 0x20000ULL, "guest_stack", false);
    std::string entryName;
    size_t loadedBytes = 0;
    bool loaded = loadMainExecutable(currentRom, rom, mem, kRomLoadBaseAddr, &entryName, &loadedBytes);

    SystemTimer timer;
    ServiceManager services;
    HidInput hid;
    GpuCmdQueue gpuQueue;
    GpuState gpuState;
    VfsArchive vfs;
    VkContext vkContext;
    Aarch64Runner runner;
    CpuContext cpu;
    cpu.reset();
    cpu.setPc(kRomLoadBaseAddr);
    cpu.setSp(kDefaultStackAddr);
    SvcDispatcher dispatcher(services, hid, mem, &timer, &gpuQueue, &gpuState, &vfs);
    EmulatorLoop loop(runner, dispatcher, &timer);

    uint64_t totalStepsAll = 0;
    uint64_t totalSvcsAll = 0;
    uint32_t lastSvcImm = 0;
    uint32_t lastSvcRes = 0;
    const char* lastStop = loaded ? "Running" : "NoExecutable";
    bool guestHalted = false;
    VOLT_LOGI("Runner core iniciado: fmt=%s size=%zu loaded=%d entry=%s",
              rom.format.c_str(), rom.sizeBytes, loaded ? 1 : 0, entryName.c_str());

    while (g_running.load()) {
        const VoltTouchState input = voltTouchSnapshot();
        hid.setButtons(toHidButtonMask(input.buttonsMask));
        hid.setLeftStick(toStickAxis(input.leftStickX), toStickAxis(-input.leftStickY));
        hid.setRightStick(toStickAxis(input.rightStickX), toStickAxis(-input.rightStickY));

        const uint64_t f = g_frameCount.fetch_add(1) + 1;
        if (loaded && !guestHalted) {
            EmulatorLoopResult sliceRes = loop.run(cpu, mem, kStepsPerTick, kTicksPerStep);
            totalStepsAll += sliceRes.totalSteps;
            totalSvcsAll += sliceRes.svcCount;
            lastSvcImm = sliceRes.lastSvcImm;
            lastSvcRes = sliceRes.lastSvcResult;
            lastStop = stopReasonName(sliceRes.stopReason);
            if (sliceRes.stopReason == EmulatorStopReason::ExitedByGuest ||
                sliceRes.stopReason == EmulatorStopReason::UnhandledSvc ||
                sliceRes.stopReason == EmulatorStopReason::InvalidInstruction ||
                sliceRes.stopReason == EmulatorStopReason::MemoryFault) guestHalted = true;
        }

        vkContext.syncFromGpuState(gpuState);
        ANativeWindow* winCopy = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            winCopy = g_window;
            if (winCopy) ANativeWindow_acquire(winCopy);
        }
        drawSurfaceFrame(winCopy, f, input, guestHalted);
        if (winCopy) ANativeWindow_release(winCopy);

        if (f % 15 == 0 || f == 1) {
            char line[768];
            std::snprintf(line, sizeof(line),
                "Fmt=%s (%s) | Entry=%s (%zu B, loaded=%s) | Frame=%llu | Stop=%s | Steps=%llu | SVC=%llu (last=0x%X, res=0x%X) | Btn=0x%X | LStick=(%d,%d) | RStick=(%d,%d) | %s",
                rom.format.c_str(), formatSizeHuman(rom.sizeBytes).c_str(),
                entryName.empty() ? "none" : entryName.c_str(), loadedBytes,
                loaded ? "yes" : "no", static_cast<unsigned long long>(f), lastStop,
                static_cast<unsigned long long>(totalStepsAll), static_cast<unsigned long long>(totalSvcsAll),
                static_cast<unsigned int>(lastSvcImm), static_cast<unsigned int>(lastSvcRes),
                static_cast<unsigned int>(input.buttonsMask), toStickAxis(input.leftStickX), toStickAxis(-input.leftStickY),
                toStickAxis(input.rightStickX), toStickAxis(-input.rightStickY), vkContext.summary().c_str());
            setStatusSafe(line);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    setStatusSafe("Parado no frame " + std::to_string(g_frameCount.load()) + " | Stop=" + lastStop);
}
} // namespace

void voltGameStart(const std::string& romPath, void* nativeWindow) {
    voltGameStop();
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_romPath = romPath;
        if (nativeWindow) {
            ANativeWindow* next = static_cast<ANativeWindow*>(nativeWindow);
            ANativeWindow_acquire(next);
            if (g_window) ANativeWindow_release(g_window);
            g_window = next;
        }
        g_status = "Carregando ROM e nucleo...";
    }
    voltTouchReset();
    g_frameCount.store(0);
    g_running.store(true);
    g_worker = std::thread(runnerLoop);
}

void voltGameSetWindow(void* nativeWindow) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    ANativeWindow* next = static_cast<ANativeWindow*>(nativeWindow);
    if (next) ANativeWindow_acquire(next);
    if (g_window) ANativeWindow_release(g_window);
    g_window = next;
}

void voltGameStop() {
    g_running.store(false);
    if (g_worker.joinable()) g_worker.join();
}

bool voltGameIsRunning() { return g_running.load(); }
uint64_t voltGameFrameCount() { return g_frameCount.load(); }
std::string voltGameStatusText() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return g_status;
}
