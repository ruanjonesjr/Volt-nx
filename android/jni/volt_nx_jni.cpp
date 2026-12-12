#include "volt_game_runner.h"
#include "volt_touch_input.h"
#include <dlfcn.h>
#include <jni.h>
#include <cstdint>
#include <cstdio>
#include <string>

#include "aarch64_decoder.h"
#include "cpu_context.h"
#include "aarch64_runner.h"
#include "cpu.h"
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

namespace {
SystemTimer g_timer;
ServiceManager g_services;
HidInput g_hid;
GpuCmdQueue g_gpuQueue;
GpuState g_gpuState;
VfsArchive g_vfs;
VkContext g_vkContext;
Aarch64Runner g_runner;
uint64_t g_buttons = 0ULL;

constexpr uint64_t kRomLoadBaseAddr = 0x00100000ULL;
constexpr uint64_t kDefaultStackAddr = 0x00800000ULL;

uint64_t toHidButtons(uint32_t mask) {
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

void setNativeWindowFromSurface(JNIEnv* env, jobject surface) {
    if (!surface) {
        voltGameSetWindow(nullptr);
        g_vkContext.detachAndroidSurface();
        return;
    }
    void* lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return;
    using FromSurface = void* (*)(JNIEnv*, jobject);
    using ReleaseWindow = void (*)(void*);
    auto fromSurface = reinterpret_cast<FromSurface>(dlsym(lib, "ANativeWindow_fromSurface"));
    auto releaseWindow = reinterpret_cast<ReleaseWindow>(dlsym(lib, "ANativeWindow_release"));
    if (fromSurface) {
        void* window = fromSurface(env, surface);
        if (window) {
            voltGameSetWindow(window);
            g_vkContext.attachAndroidSurface(window);
            if (releaseWindow) releaseWindow(window);
        }
    }
    dlclose(lib);
}

const char* stopReasonToString(EmulatorStopReason reason) {
    switch (reason) {
        case EmulatorStopReason::BudgetExhausted: return "BudgetExhausted";
        case EmulatorStopReason::ExitedByGuest: return "ExitedByGuest";
        case EmulatorStopReason::UnhandledSvc: return "UnhandledSvc";
        case EmulatorStopReason::InvalidInstruction: return "InvalidInstruction";
        case EmulatorStopReason::MemoryFault: return "MemoryFault";
        default: return "Unknown";
    }
}
} // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_com_voltnx_MainActivity_nativeAdvanceTicks(JNIEnv*, jobject, jlong frames) {
    uint64_t safeFrames = frames > 0 ? static_cast<uint64_t>(frames) : 0ULL;
    return static_cast<jlong>(g_timer.advanceFrames(safeFrames, 60ULL));
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_MainActivity_nativeGetStatus(JNIEnv* env, jobject, jlong buttons) {
    g_buttons = static_cast<uint64_t>(buttons);
    g_hid.setButtons(g_buttons);
    g_vkContext.syncFromGpuState(g_gpuState);
    std::string info = g_timer.summary() + " | HID=0x" + std::to_string(g_buttons) + " | " + g_vkContext.summary();
    return env->NewStringUTF(info.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_MainActivity_nativeRunRom(JNIEnv* env, jobject, jstring jRomPath, jlong frames, jlong buttons) {
    std::string romPath;
    if (jRomPath) {
        const char* chars = env->GetStringUTFChars(jRomPath, nullptr);
        if (chars) { romPath.assign(chars); env->ReleaseStringUTFChars(jRomPath, chars); }
    }
    uint64_t safeFrames = frames > 0 ? static_cast<uint64_t>(frames) : 1ULL;
    g_buttons = static_cast<uint64_t>(buttons);
    g_hid.setButtons(g_buttons);
    g_timer.advanceFrames(safeFrames, 60ULL);
    if (romPath.empty()) return env->NewStringUTF("ERRO: Caminho de ROM vazio");

    RomInfo rom = inspectRomFile(romPath);
    if (!rom.ok) return env->NewStringUTF("ERRO: Falha ao abrir/inspecionar ROM");
    Memory mem(16ULL * 1024ULL * 1024ULL);
    mem.mapRegion(kRomLoadBaseAddr, 4ULL * 1024ULL * 1024ULL, "rom_exec", true);
    mem.mapRegion(kDefaultStackAddr - 0x10000ULL, 0x20000ULL, "guest_stack", false);
    std::string entryName;
    size_t loadedBytes = 0;
    bool loaded = loadMainExecutable(romPath, rom, mem, kRomLoadBaseAddr, &entryName, &loadedBytes);
    CpuContext cpu;
    cpu.reset();
    cpu.setPc(kRomLoadBaseAddr);
    cpu.setSp(kDefaultStackAddr);
    SvcDispatcher dispatcher(g_services, g_hid, mem, &g_timer, &g_gpuQueue, &g_gpuState, &g_vfs);
    EmulatorLoop loop(g_runner, dispatcher, &g_timer);
    EmulatorLoopResult res = loop.run(cpu, mem, safeFrames * 1000ULL, 10ULL);
    char buf[1024];
    std::snprintf(buf, sizeof(buf),
        "Fmt=%s (%s) | Entry=%s (%zu B, loaded=%s) | Stop=%s | Steps=%llu | SVC=%llu (last=0x%X, res=0x%X)",
        rom.format.c_str(), formatSizeHuman(rom.sizeBytes).c_str(),
        entryName.empty() ? "none" : entryName.c_str(), loadedBytes, loaded ? "yes" : "no",
        stopReasonToString(res.stopReason), static_cast<unsigned long long>(res.totalSteps),
        static_cast<unsigned long long>(res.svcCount), static_cast<unsigned int>(res.lastSvcImm),
        static_cast<unsigned int>(res.lastSvcResult));
    return env->NewStringUTF(buf);
}

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeSetSurface(JNIEnv* env, jobject, jobject surface) {
    setNativeWindowFromSurface(env, surface);
}

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeSetTouchButton(JNIEnv*, jobject, jint buttonMask, jboolean pressed) {
    voltTouchSetButton(static_cast<uint32_t>(buttonMask), pressed == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeSetLeftStick(JNIEnv*, jobject, jfloat x, jfloat y) {
    voltTouchSetLeftStick(static_cast<float>(x), static_cast<float>(y));
}

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeSetRightStick(JNIEnv*, jobject, jfloat x, jfloat y) {
    voltTouchSetRightStick(static_cast<float>(x), static_cast<float>(y));
}

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeStartContinuousRom(JNIEnv* env, jobject, jstring jRomPath) {
    if (!jRomPath) return;
    const char* path = env->GetStringUTFChars(jRomPath, nullptr);
    if (!path) return;
    const std::string romPath(path);
    env->ReleaseStringUTFChars(jRomPath, path);
    voltGameStart(romPath, nullptr);
}

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeStopContinuousRom(JNIEnv*, jobject) {
    voltGameStop();
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_MainActivity_nativeGetContinuousStatus(JNIEnv* env, jobject) {
    return env->NewStringUTF(voltGameStatusText().c_str());
}
