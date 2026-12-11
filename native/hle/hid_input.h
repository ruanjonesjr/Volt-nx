#pragma once
#include <cstdint>
#include <string>

enum HidButton : uint64_t {
    HID_BTN_A = (1ULL << 0),
    HID_BTN_B = (1ULL << 1),
    HID_BTN_X = (1ULL << 2),
    HID_BTN_Y = (1ULL << 3),
    HID_BTN_L = (1ULL << 6),
    HID_BTN_R = (1ULL << 7),
    HID_BTN_ZL = (1ULL << 8),
    HID_BTN_ZR = (1ULL << 9),
    HID_BTN_PLUS = (1ULL << 10),
    HID_BTN_MINUS = (1ULL << 11),
    HID_BTN_LEFT = (1ULL << 12),
    HID_BTN_UP = (1ULL << 13),
    HID_BTN_RIGHT = (1ULL << 14),
    HID_BTN_DOWN = (1ULL << 15)
};

struct AnalogStick {
    int32_t x = 0;
    int32_t y = 0;
};

class HidInput {
public:
    void setButtons(uint64_t mask) { buttons_ = mask; }
    void pressButton(uint64_t mask) { buttons_ |= mask; }
    void releaseButton(uint64_t mask) { buttons_ &= ~mask; }
    bool isPressed(uint64_t mask) const { return (buttons_ & mask) == mask; }
    uint64_t buttons() const { return buttons_; }

    void setLeftStick(int32_t x, int32_t y) { leftStick_ = {x, y}; }
    void setRightStick(int32_t x, int32_t y) { rightStick_ = {x, y}; }
    AnalogStick leftStick() const { return leftStick_; }
    AnalogStick rightStick() const { return rightStick_; }
    std::string summary() const;

private:
    uint64_t buttons_ = 0ULL;
    AnalogStick leftStick_{};
    AnalogStick rightStick_{};
};
