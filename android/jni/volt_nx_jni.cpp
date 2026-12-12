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

const char* stopReasonToString(EmulatorStopReason reason) {
    switch (reason) {
        case EmulatorStopReason::BudgetExhausted:    return "BudgetExhausted";
        case EmulatorStopReason::ExitedByGuest:      return "ExitedByGuest";
        case EmulatorStopReason::UnhandledSvc:       return "UnhandledSvc";
        case EmulatorStopReason::InvalidInstruction: return "InvalidInstruction";
        case EmulatorStopReason::MemoryFault:        return "MemoryFault";
        default:                                     return "Unknown";
    }
}
} // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_com_voltnx_MainActivity_nativeAdvanceTicks(JNIEnv* /*env*/, jobject /*thiz*/, jlong frames) {
    uint64_t safeFrames = frames > 0 ? static_cast<uint64_t>(frames) : 0ULL;
    return static_cast<jlong>(g_timer.advanceFrames(safeFrames, 60ULL));
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_MainActivity_nativeGetStatus(JNIEnv* env, jobject /*thiz*/, jlong buttons) {
    g_buttons = static_cast<uint64_t>(buttons);
    g_hid.setButtons(g_buttons);
    g_vkContext.syncFromGpuState(g_gpuState);
    std::string info = g_timer.summary() + " | HID=0x" + std::to_string(g_buttons) + " | " + g_vkContext.summary();
    return env->NewStringUTF(info.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_MainActivity_nativeRunRom(JNIEnv* env, jobject /*thiz*/, jstring jRomPath, jlong frames, jlong buttons) {
    std::string romPath;
    if (jRomPath != nullptr) {
        const char* chars = env->GetStringUTFChars(jRomPath, nullptr);
        if (chars != nullptr) {
            romPath.assign(chars);
            env->ReleaseStringUTFChars(jRomPath, chars);
        }
    }

    uint64_t safeFrames = frames > 0 ? static_cast<uint64_t>(frames) : 1ULL;
    g_buttons = static_cast<uint64_t>(buttons);
    g_hid.setButtons(g_buttons);
    g_timer.advanceFrames(safeFrames, 60ULL);

    if (romPath.empty()) {
        std::string msg = "ERRO: Caminho de ROM vazio | " + g_timer.summary();
        return env->NewStringUTF(msg.c_str());
    }

    RomInfo rom = inspectRomFile(romPath);
    if (!rom.ok) {
        std::string msg = "ERRO: Falha ao abrir/inspecionar ROM em " + romPath + " | " + g_timer.summary();
        return env->NewStringUTF(msg.c_str());
    }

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

    uint64_t maxSteps = safeFrames * 1000ULL;
    EmulatorLoopResult res = loop.run(cpu, mem, maxSteps, 10ULL);

    char buf[1024];
    std::snprintf(
        buf,
        sizeof(buf),
        "Fmt=%s (%s) | Entry=%s (%zu B, loaded=%s) | Stop=%s | Steps=%llu | SVC=%llu (last=0x%X, res=0x%X) | %s",
        rom.format.c_str(),
        formatSizeHuman(rom.sizeBytes).c_str(),
        entryName.empty() ? "none" : entryName.c_str(),
        loadedBytes,
        loaded ? "yes" : "no",
        stopReasonToString(res.stopReason),
        static_cast<unsigned long long>(res.totalSteps),
        static_cast<unsigned long long>(res.svcCount),
        static_cast<unsigned int>(res.lastSvcImm),
        static_cast<unsigned int>(res.lastSvcResult),
        ([&cpu]() { g_vkContext.syncFromGpuState(g_gpuState); return EmulatorDiagnostics::buildSummary(&cpu, &g_services, &g_timer, &g_gpuState) + " | " + g_vkContext.summary(); })().c_str()
    );

    return env->NewStringUTF(buf);
}


extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeSetSurface(JNIEnv* env, jobject, jobject surface) {
    if (!surface) {
        g_vkContext.detachAndroidSurface();
        return;
    }
    void* androidLib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!androidLib) {
        return;
    }
    using PFN_fromSurface = void* (*)(JNIEnv*, jobject);
    auto fromSurface = reinterpret_cast<PFN_fromSurface>(dlsym(androidLib, "ANativeWindow_fromSurface"));
    if (fromSurface) {
        void* win = fromSurface(env, surface);
        g_vkContext.attachAndroidSurface(win);
    }
    dlclose(androidLib);
}

extern "C" {

JNIEXPORT void JNICALL
Java_com_voltnx_app_MainActivity_nativeSetTouchButton(
    JNIEnv* /*env*/, jobject /*thiz*/, jint buttonMask, jboolean pressed) {
    voltTouchSetButton(static_cast<uint32_t>(buttonMask), pressed == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_voltnx_app_MainActivity_nativeSetLeftStick(
    JNIEnv* /*env*/, jobject /*thiz*/, jfloat x, jfloat y) {
    voltTouchSetLeftStick(static_cast<float>(x), static_cast<float>(y));
}

} // extern "C"

extern "C" {

JNIEXPORT void JNICALL
Java_com_voltnx_app_MainActivity_nativeStartContinuousRom(
    JNIEnv* env, jobject /*thiz*/, jstring jRomPath) {
    if (!jRomPath) return;
    const char* cPath = env->GetStringUTFChars(jRomPath, nullptr);
    if (cPath) {
        VoltTouchState t = voltTouchSnapshot();
        g_hid.setButtons(t.buttons);
        voltGameStart(std::string(cPath), nullptr);
        env->ReleaseStringUTFChars(jRomPath, cPath);
    }
}

JNIEXPORT void JNICALL
Java_com_voltnx_app_MainActivity_nativeStopContinuousRom(
    JNIEnv* /*env*/, jobject /*thiz*/) {
    voltGameStop();
}

JNIEXPORT jstring JNICALL
Java_com_voltnx_app_MainActivity_nativeGetContinuousStatus(
    JNIEnv* env, jobject /*thiz*/) {
    VoltTouchState t = voltTouchSnapshot();
    g_hid.setButtons(t.buttons);
    return env->NewStringUTF(voltGameStatusText().c_str());
}

} // extern "C"
