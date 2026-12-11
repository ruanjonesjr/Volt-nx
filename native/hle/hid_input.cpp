#include "hid_input.h"
#include <sstream>

std::string HidInput::summary() const {
    std::ostringstream oss;
    oss << "Buttons=0x" << std::hex << buttons_
        << std::dec << " LX=" << leftStick_.x << " LY=" << leftStick_.y
        << " RX=" << rightStick_.x << " RY=" << rightStick_.y;
    return oss.str();
}
