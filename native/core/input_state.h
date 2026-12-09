#pragma once
#include <cstdint>
#include <string>

enum ButtonMask : uint32_t {
    BTN_A     = 1U << 0,
    BTN_B     = 1U << 1,
    BTN_X     = 1U << 2,
    BTN_Y     = 1U << 3,
    BTN_PLUS  = 1U << 4,
    BTN_MINUS = 1U << 5,
    BTN_LEFT  = 1U << 6,
    BTN_RIGHT = 1U << 7,
    BTN_UP    = 1U << 8,
    BTN_DOWN  = 1U << 9,
};

struct InputState {
    uint32_t buttons = 0;
    int16_t lx = 0;
    int16_t ly = 0;
    int16_t rx = 0;
    int16_t ry = 0;

    void press(uint32_t mask) { buttons |= mask; }
    void release(uint32_t mask) { buttons &= ~mask; }
    bool isPressed(uint32_t mask) const { return (buttons & mask) != 0; }
    std::string summary() const;
};
