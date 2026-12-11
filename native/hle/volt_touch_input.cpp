#include "volt_touch_input.h"
#include <mutex>

namespace {
std::mutex g_touchMutex;
VoltTouchState g_touchState;
} // namespace

void voltTouchSetButton(uint32_t buttonMask, bool pressed) {
    std::lock_guard<std::mutex> lock(g_touchMutex);
    if (pressed) {
        g_touchState.buttonsMask |= buttonMask;
    } else {
        g_touchState.buttonsMask &= ~buttonMask;
    }
}

void voltTouchSetLeftStick(float x, float y) {
    if (x < -1.0f) x = -1.0f;
    if (x >  1.0f) x =  1.0f;
    if (y < -1.0f) y = -1.0f;
    if (y >  1.0f) y =  1.0f;
    std::lock_guard<std::mutex> lock(g_touchMutex);
    g_touchState.leftStickX = x;
    g_touchState.leftStickY = y;
}

VoltTouchState voltTouchSnapshot() {
    std::lock_guard<std::mutex> lock(g_touchMutex);
    return g_touchState;
}
