#include "gpu_state.h"

GpuState::GpuState(const GpuState& other)
    : viewportWidth_(other.viewportWidth_), viewportHeight_(other.viewportHeight_),
      boundShader_(other.boundShader_), fbWidth_(other.fbWidth_), fbHeight_(other.fbHeight_),
      fbFormat_(other.fbFormat_), fbAddress_(other.fbAddress_), frameCount_(other.frameCount_),
      drawCalls_(other.drawCalls_), clearCalls_(other.clearCalls_),
      lastClearColor_(other.lastClearColor_.load(std::memory_order_relaxed)),
      totalVertices_(other.totalVertices_), totalInstances_(other.totalInstances_),
      lastDraw_(other.lastDraw_),
      blendState_(other.blendState_), scissor_(other.scissor_), textures_(other.textures_) {}

GpuState& GpuState::operator=(const GpuState& other) {
    if (this == &other) return *this;
    viewportWidth_ = other.viewportWidth_;
    viewportHeight_ = other.viewportHeight_;
    boundShader_ = other.boundShader_;
    fbWidth_ = other.fbWidth_;
    fbHeight_ = other.fbHeight_;
    fbFormat_ = other.fbFormat_;
    fbAddress_ = other.fbAddress_;
    frameCount_ = other.frameCount_;
    drawCalls_ = other.drawCalls_;
    clearCalls_ = other.clearCalls_;
    lastClearColor_.store(other.lastClearColor_.load(std::memory_order_relaxed),
                          std::memory_order_relaxed);
    totalVertices_ = other.totalVertices_;
    totalInstances_ = other.totalInstances_;
    lastDraw_ = other.lastDraw_;
    blendState_ = other.blendState_;
    scissor_ = other.scissor_;
    textures_ = other.textures_;
    return *this;
}

void GpuState::enqueueClear(uint32_t color) {
    lastClearColor_.store(color, std::memory_order_relaxed);
    ++clearCalls_;
}

void GpuState::enqueueDraw(int vertexCount, int instanceCount, uint32_t firstVertex) {
    lastDraw_.firstVertex = firstVertex;
    lastDraw_.vertexCount = vertexCount > 0 ? static_cast<uint32_t>(vertexCount) : 0U;
    lastDraw_.instanceCount = instanceCount > 0 ? static_cast<uint32_t>(instanceCount) : 0U;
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
