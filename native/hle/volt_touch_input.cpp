#include "volt_touch_input.h"
#include <algorithm>
#include <cmath>
#include <mutex>

namespace {
std::mutex g_touchMutex;
VoltTouchState g_touchState;

void normalizeStick(float& x, float& y) {
    if (!std::isfinite(x)) x = 0.0f;
    if (!std::isfinite(y)) y = 0.0f;
    const float magnitude = std::sqrt(x * x + y * y);
    if (magnitude > 1.0f) {
        x /= magnitude;
        y /= magnitude;
    }
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);
}
}

void voltTouchSetButton(uint32_t buttonMask, bool pressed) {
    std::lock_guard<std::mutex> lock(g_touchMutex);
    if (pressed) g_touchState.buttonsMask |= buttonMask;
    else g_touchState.buttonsMask &= ~buttonMask;
}

void voltTouchSetLeftStick(float x, float y) {
    normalizeStick(x, y);
    std::lock_guard<std::mutex> lock(g_touchMutex);
    g_touchState.leftStickX = x;
    g_touchState.leftStickY = y;
}

void voltTouchSetRightStick(float x, float y) {
    normalizeStick(x, y);
    std::lock_guard<std::mutex> lock(g_touchMutex);
    g_touchState.rightStickX = x;
    g_touchState.rightStickY = y;
}

void voltTouchReset() {
    std::lock_guard<std::mutex> lock(g_touchMutex);
    g_touchState = VoltTouchState{};
}

VoltTouchState voltTouchSnapshot() {
    std::lock_guard<std::mutex> lock(g_touchMutex);
    return g_touchState;
}
