#include <jni.h>
#include <string>
#include "cpu_context.h"
#include "emulator_diagnostics.h"
#include "gpu_state.h"
#include "service_manager.h"
#include "system_timer.h"

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_emulator_MainActivity_nativeDiagnosticsSummary(JNIEnv* env, jobject /* thiz */) {
    CpuContext cpu;
    ServiceManager services;
    SystemTimer timer;
    GpuState gpu;
    std::string summary = EmulatorDiagnostics::buildSummary(&cpu, &services, &timer, &gpu);
    return env->NewStringUTF(summary.c_str());
}
