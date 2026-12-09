#pragma once
#include <cstdint>
#include <string>

class GpuState {
public:
    void beginFrame();
    void setViewport(int width, int height);
    void setFramebuffer(int width, int height, const std::string& format = "RGBA8", uint64_t addr = 0x00500000ULL);
    void bindShader(int shaderId);
    void enqueueClear(uint32_t rgba);
    void bindVertexBuffer(uint64_t addr);
    void bindIndexBuffer(uint64_t addr);
    void enqueueDraw(int vertexCount, int instanceCount = 1);
    void endFrame();

    std::string summary() const;

private:
    int frames_ = 0;
    int clears_ = 0;
    int draws_ = 0;
    int totalVertices_ = 0;
    int viewportW_ = 1280;
    int viewportH_ = 720;
    int fbWidth_ = 1280;
    int fbHeight_ = 720;
    std::string fbFormat_ = "RGBA8";
    uint64_t fbAddr_ = 0x00500000ULL;
    int boundShader_ = 0;
    uint32_t lastClear_ = 0;
    uint64_t vboAddr_ = 0;
    uint64_t iboAddr_ = 0;
    int pendingCmds_ = 0;
};
