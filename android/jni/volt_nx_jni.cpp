#include "volt_touch_input.h"
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <cstdint>
#include <atomic>
#include <cstdio>
#include <chrono>
#include <thread>
#include <string>

#include "aarch64_decoder.h"
#include "cpu_context.h"
#include "aarch64_runner.h"
#include "cpu.h"
#include "emulator_diagnostics.h"
#include "emulator_loop.h"
#include "guest_process.h"
#include "gpu_cmd_queue.h"
#include "gpu_state.h"
#include "scheduler.h"
#include "hid_input.h"
#include "memory.h"
#include "rom_loader.h"
#include "service_manager.h"
#include "svc_dispatcher.h"
#include "system_timer.h"
#include "vfs_archive.h"
#include "vk_context.h"
#include "android_presenter.h"

namespace {
SystemTimer g_timer;
ServiceManager g_services;
HidInput g_hid;
GpuCmdQueue g_gpuQueue;
GpuState g_gpuState;
VfsArchive g_vfs;
VkContext g_vkContext;
AndroidVulkanPresenter g_presenter;
Aarch64Runner g_runner;
uint64_t g_buttons = 0ULL;
std::atomic<bool> g_guestStopRequested{true};
std::atomic<bool> g_surfaceAttached{false};

constexpr uint64_t kRomLoadBaseAddr = 0x00100000ULL;

const char* stopReasonToString(EmulatorStopReason reason) {
    switch (reason) {
        case EmulatorStopReason::BudgetExhausted:    return "BudgetExhausted";
        case EmulatorStopReason::ExitedByGuest:      return "ExitedByGuest";
        case EmulatorStopReason::UnhandledSvc:       return "UnhandledSvc";
        case EmulatorStopReason::InvalidInstruction: return "InvalidInstruction";
        case EmulatorStopReason::MemoryFault:        return "MemoryFault";
        case EmulatorStopReason::NoRunnableThreads:  return "NoRunnableThreads";
        default:                                     return "Unknown";
    }
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeSetButtons(JNIEnv*, jobject, jlong buttons) {
    g_buttons = static_cast<uint64_t>(buttons);
    g_hid.setButtons(g_buttons);
}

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
    std::string info = g_timer.summary() + " | HID=0x" + std::to_string(g_buttons) +
        " | " + g_vkContext.summary() + " | Presenter=" + g_presenter.status() +
        " | GPU=" + g_presenter.gpuName() + " | Presented=" + std::to_string(g_presenter.presentedFrames());
    return env->NewStringUTF(info.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_MainActivity_nativeRunRom(JNIEnv* env, jobject, jstring jRomPath, jlong frames, jlong buttons) {
    std::string romPath;
    if (jRomPath != nullptr) {
        const char* chars = env->GetStringUTFChars(jRomPath, nullptr);
        if (chars != nullptr) { romPath.assign(chars); env->ReleaseStringUTFChars(jRomPath, chars); }
    }
    (void)frames;
    g_buttons = static_cast<uint64_t>(buttons);
    g_hid.setButtons(g_buttons);
    g_timer.advanceFrames(1ULL, 60ULL);
    if (romPath.empty()) return env->NewStringUTF("ERRO: Caminho de ROM vazio");

    RomInfo rom = inspectRomFile(romPath);
    if (!rom.ok) return env->NewStringUTF(("ERRO: Falha ao inspecionar ROM | " + g_timer.summary()).c_str());

    Memory mem(16ULL * 1024ULL * 1024ULL);
    GuestProcess process;
    GuestProcessConfig processConfig;
    processConfig.imageBase = kRomLoadBaseAddr;
    processConfig.stackSize = 0x20000U;
    std::string entryName;
    bool loaded = process.loadFile(romPath, rom, mem, processConfig, &entryName);
    const size_t loadedBytes = process.info().imageBytes;
    const uint64_t entryPoint = process.info().entryPoint;
    if (!loaded) {
        std::string reason = "ROM reconhecida (" + rom.format + "), mas nenhum executável NSO/NRO independente foi encontrado. "
            "Este build ainda não decodifica/descriptografa NCA nem monta ExeFS; o jogo não foi iniciado. "
            "Entry: " + (entryName.empty() ? std::string("nenhuma") : entryName) +
            " | NCA=" + std::to_string(rom.ncaCount) +
            " | candidatos em NCA=" + [&rom]() { size_t count=0; for (const auto& nca : rom.ncaEntries) count += nca.programFiles.size(); return std::to_string(count); }() +
            " | " + formatSizeHuman(rom.sizeBytes);
        return env->NewStringUTF(reason.c_str());
    }

    // The Android Surface callback can arrive just after the ROM picker closes.
    // Wait briefly for the game screen before starting the guest, otherwise the
    // first execution slice could finish before the continuous run loop is armed.
    for (unsigned wait =  0; wait < 200U && !g_surfaceAttached.load(); ++wait) {
        if (g_guestStopRequested.load()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        else break;
    }
    if (!g_surfaceAttached.load()) {
        return env->NewStringUTF("Execução não iniciada: Surface da tela de jogo não foi anexada.");
    }

    HleScheduler scheduler;
    const uint32_t mainThreadId = scheduler.spawnThread("main", process.mainThread(), processConfig.priority);
    if (mainThreadId == 0U || !scheduler.startThread(mainThreadId)) {
        return env->NewStringUTF("ERRO: não foi possível criar a thread principal do processo.");
    }
    CpuContext cpu = process.mainThread();
    SvcDispatcher dispatcher(g_services, g_hid, mem, &g_timer, &g_gpuQueue, &g_gpuState, &g_vfs, &scheduler);
    EmulatorLoop loop(g_runner, dispatcher, &g_timer);
    // Keep the guest alive across bounded execution slices. Android calls this
    // JNI method from its boot worker; detaching the game surface requests stop.
    EmulatorLoopResult res{};
    constexpr uint64_t kExecutionSliceSteps = 100000ULL;
    while (!g_guestStopRequested.load()) {
        res = loop.runScheduled(scheduler, mem, kExecutionSliceSteps, 20000ULL, 10ULL);
        if (res.stopReason != EmulatorStopReason::BudgetExhausted) break;
    }
    if (const EmulatedThread* mainThread = scheduler.findThread(mainThreadId)) cpu = mainThread->context;
    char buf[1200];
    std::snprintf(buf, sizeof(buf),
        "Fmt=%s (%s) | Entry=%s (%zu B, pc=0x%llX, loaded=%s) | Stop=%s | Steps=%llu | SVC=%llu (last=0x%X, res=0x%X) | %s | %s",
        rom.format.c_str(), formatSizeHuman(rom.sizeBytes).c_str(),
        entryName.empty() ? "none" : entryName.c_str(), loadedBytes, static_cast<unsigned long long>(entryPoint), loaded ? "yes" : "no",
        stopReasonToString(res.stopReason), static_cast<unsigned long long>(res.totalSteps),
        static_cast<unsigned long long>(res.svcCount), static_cast<unsigned int>(res.lastSvcImm),
        static_cast<unsigned int>(res.lastSvcResult),
        ([&cpu]() { g_vkContext.syncFromGpuState(g_gpuState); return EmulatorDiagnostics::buildSummary(&cpu, &g_services, &g_timer, &g_gpuState); })().c_str(),
        g_presenter.status().c_str());
    return env->NewStringUTF(buf);
}

extern "C" JNIEXPORT void JNICALL
Java_com_voltnx_MainActivity_nativeSetSurface(JNIEnv* env, jobject, jobject surface, jint width, jint height) {
    if (!surface) {
        g_guestStopRequested.store(true);
        g_surfaceAttached.store(false);
        g_presenter.detach();
        g_vkContext.detachAndroidSurface();
        return;
    }
    g_guestStopRequested.store(true);
    ANativeWindow* window = ANativeWindow_fromSurface(env, surface);
    if (!window) return;
    g_vkContext.attachAndroidSurface(window);
    g_presenter.attach(window, static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    g_surfaceAttached.store(true);
    g_guestStopRequested.store(false);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_voltnx_MainActivity_nativeRenderFrame(JNIEnv*, jobject) {
    return g_presenter.renderFrame(g_gpuState.lastClearColor()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" {
JNIEXPORT void JNICALL
Java_com_voltnx_emulator_MainActivity_nativeSetTouchButton(JNIEnv*, jobject, jint buttonMask, jboolean pressed) {
    voltTouchSetButton(static_cast<uint32_t>(buttonMask), pressed == JNI_TRUE);
}
JNIEXPORT void JNICALL
Java_com_voltnx_emulator_MainActivity_nativeSetLeftStick(JNIEnv*, jobject, jfloat x, jfloat y) {
    voltTouchSetLeftStick(static_cast<float>(x), static_cast<float>(y));
}
}
