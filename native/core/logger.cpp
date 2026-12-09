#include "logger.h"
#include <iostream>

#if defined(__ANDROID__) && defined(VOLT_NX_USE_ANDROID_LOG)
#include <android/log.h>
#define VNX_LOG(prio, tag, msg) __android_log_print(prio, (tag), "%s", (msg))
#else
#define VNX_LOG(prio, tag, msg) ((void)0)
#endif

void logInfo(const std::string& tag, const std::string& msg) {
    std::cout << "[INFO][" << tag << "] " << msg << "\n";
    VNX_LOG(ANDROID_LOG_INFO, ("VOLT-NX:" + tag).c_str(), msg.c_str());
}

void logWarn(const std::string& tag, const std::string& msg) {
    std::cout << "[WARN][" << tag << "] " << msg << "\n";
    VNX_LOG(ANDROID_LOG_WARN, ("VOLT-NX:" + tag).c_str(), msg.c_str());
}

void logError(const std::string& tag, const std::string& msg) {
    std::cerr << "[ERR][" << tag << "] " << msg << "\n";
    VNX_LOG(ANDROID_LOG_ERROR, ("VOLT-NX:" + tag).c_str(), msg.c_str());
}
