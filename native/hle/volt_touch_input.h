#pragma once
#include <cstdint>

enum VoltButton : uint32_t {
    VOLT_BTN_A          = 1u << 0,
    VOLT_BTN_B          = 1u << 1,
    VOLT_BTN_X          = 1u << 2,
    VOLT_BTN_Y          = 1u << 3,
    VOLT_BTN_DPAD_UP    = 1u << 4,
    VOLT_BTN_DPAD_DOWN  = 1u << 5,
    VOLT_BTN_DPAD_LEFT  = 1u << 6,
    VOLT_BTN_DPAD_RIGHT = 1u << 7,
    VOLT_BTN_PLUS       = 1u << 8,
    VOLT_BTN_MINUS      = 1u << 9,
    VOLT_BTN_L          = 1u << 10,
    VOLT_BTN_R          = 1u << 11,
    VOLT_BTN_ZL         = 1u << 12,
    VOLT_BTN_ZR         = 1u << 13,
};

struct VoltTouchState {
    uint32_t buttonsMask = 0u;
    float leftStickX = 0.0f;
    float leftStickY = 0.0f;
    float rightStickX = 0.0f;
    float rightStickY = 0.0f;
};

void voltTouchSetButton(uint32_t buttonMask, bool pressed);
void voltTouchSetLeftStick(float x, float y);
void voltTouchSetRightStick(float x, float y);
void voltTouchReset();
VoltTouchState voltTouchSnapshot();
