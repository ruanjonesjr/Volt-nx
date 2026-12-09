#include "gpu.h"
#include "logger.h"
#include <sstream>

void GpuState::beginFrame() {
    frames_++;
    pendingCmds_ = 0;
}

void GpuState::setViewport(int width, int height) {
    viewportW_ = width;
    viewportH_ = height;
    pendingCmds_++;
}

void GpuState::setFramebuffer(int width, int height, const std::string& format, uint64_t addr) {
    fbWidth_ = width;
    fbHeight_ = height;
    fbFormat_ = format;
    fbAddr_ = addr;
    pendingCmds_++;
}

void GpuState::bindShader(int shaderId) {
    boundShader_ = shaderId;
    pendingCmds_++;
}

void GpuState::enqueueClear(uint32_t rgba) {
    lastClear_ = rgba;
    clears_++;
    pendingCmds_++;
}

void GpuState::bindVertexBuffer(uint64_t addr) {
    vboAddr_ = addr;
    pendingCmds_++;
}

void GpuState::bindIndexBuffer(uint64_t addr) {
    iboAddr_ = addr;
    pendingCmds_++;
}

void GpuState::enqueueDraw(int vertexCount, int instanceCount) {
    draws_++;
    totalVertices_ += vertexCount * (instanceCount > 0 ? instanceCount : 1);
    pendingCmds_++;
}

void GpuState::endFrame() {
    std::ostringstream oss;
    oss << "Frame #" << frames_
        << " | vp=" << viewportW_ << "x" << viewportH_
        << " | fb=" << fbWidth_ << "x" << fbHeight_ << "(" << fbFormat_ << ")"
        << " | shader=" << boundShader_
        << " | clear=0x" << std::hex << lastClear_ << std::dec
        << " | cmds=" << pendingCmds_
        << " | totalDraws=" << draws_;
    logInfo("GPU", oss.str());
}

std::string GpuState::summary() const {
    std::ostringstream oss;
    oss << "frames=" << frames_
        << ", clears=" << clears_
        << ", draws=" << draws_
        << ", vp=" << viewportW_ << "x" << viewportH_
        << ", fb=" << fbWidth_ << "x" << fbHeight_ << "@" << fbFormat_
        << ", sh=" << boundShader_
        << ", vbo=0x" << std::hex << vboAddr_
        << ", ibo=0x" << iboAddr_ << std::dec;
    return oss.str();
}
