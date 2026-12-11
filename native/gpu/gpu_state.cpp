#include "gpu_state.h"

void GpuState::setViewport(int width, int height) {
    viewportWidth_ = width;
    viewportHeight_ = height;
}

void GpuState::enqueueClear(uint32_t color) {
    lastClearColor_.store(color, std::memory_order_relaxed);
    ++clearCalls_;
}

void GpuState::enqueueDraw(int vertexCount, int instanceCount) {
    if (vertexCount > 0) totalVertices_ += static_cast<uint64_t>(vertexCount);
    if (instanceCount > 0) totalInstances_ += static_cast<uint64_t>(instanceCount);
    ++drawCalls_;
}

void GpuState::endFrame() {
    ++frameCount_;
}

void GpuState::bindShader(int shaderId) {
    boundShader_ = shaderId;
}

void GpuState::setFramebuffer(int width, int height, const std::string& format, uint64_t address) {
    fbWidth_ = width;
    fbHeight_ = height;
    fbFormat_ = format;
    fbAddress_ = address;
}

void GpuState::bindTexture(uint32_t slot, int width, int height, uint64_t address) {
    textures_[slot] = TextureBinding{slot, width, height, address};
}

void GpuState::setBlendState(bool enabled, uint32_t srcFactor, uint32_t dstFactor) {
    blendState_ = BlendState{enabled, srcFactor, dstFactor};
}

void GpuState::setScissor(int x, int y, int width, int height) {
    scissor_ = ScissorRect{x, y, width, height};
}

bool GpuState::hasTexture(uint32_t slot) const {
    return textures_.find(slot) != textures_.end();
}

TextureBinding GpuState::getTexture(uint32_t slot) const {
    auto it = textures_.find(slot);
    return (it != textures_.end()) ? it->second : TextureBinding{};
}
