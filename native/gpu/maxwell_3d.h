#pragma once
#include <cstdint>
#include <vector>

class GpuState;
class Memory;

struct MaxwellMethod {
    uint8_t subchannel = 0;
    uint16_t method = 0;
    uint32_t argument = 0;
};

class Maxwell3DProcessor {
public:
    bool submit(const Memory& memory, uint64_t address, uint64_t sizeBytes, GpuState& output);
    uint64_t decodedMethods() const { return decodedMethods_; }
    uint64_t drawCalls() const { return drawCalls_; }
    uint64_t clearCalls() const { return clearCalls_; }
    uint16_t boundClass() const { return boundClass_; }

private:
    bool decode(const Memory& memory, uint64_t address, uint64_t sizeBytes,
                std::vector<MaxwellMethod>& methods) const;
    bool execute(const MaxwellMethod& method, GpuState& output);

    uint16_t boundClass_ = 0;
    uint32_t viewportWidth_ = 1280;
    uint32_t viewportHeight_ = 720;
    uint32_t vertexStart_ = 0;
    float clearColor_[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    uint64_t decodedMethods_ = 0;
    uint64_t drawCalls_ = 0;
    uint64_t clearCalls_ = 0;
};
