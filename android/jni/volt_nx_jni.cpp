#include <jni.h>
#include <cstdint>
#include <string>
#include "system_timer.h"
#include "service_manager.h"
#include "hid_input.h"

namespace {
SystemTimer g_timer;
ServiceManager g_services;
uint64_t g_buttons = 0ULL;
} // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_com_voltnx_MainActivity_nativeAdvanceTicks(JNIEnv* /*env*/, jobject /*thiz*/, jlong frames) {
    uint64_t safeFrames = frames > 0 ? static_cast<uint64_t>(frames) : 0ULL;
    return static_cast<jlong>(g_timer.advanceFrames(safeFrames, 60ULL));
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_voltnx_MainActivity_nativeGetStatus(JNIEnv* env, jobject /*thiz*/, jlong buttons) {
    (void)g_services;
    g_buttons = static_cast<uint64_t>(buttons);
    std::string info = g_timer.summary() + " | HID=0x" + std::to_string(g_buttons);
    return env->NewStringUTF(info.c_str());
}
