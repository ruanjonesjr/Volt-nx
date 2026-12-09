#include "input_state.h"
#include <sstream>

std::string InputState::summary() const {
    std::ostringstream oss;
    oss << "mask=0x" << std::hex << buttons << std::dec
        << " | L=(" << lx << "," << ly << ")"
        << " | R=(" << rx << "," << ry << ")";
    return oss.str();
}
