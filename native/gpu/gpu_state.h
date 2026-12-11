#pragma once
#include <cstdint>
#include <atomic>
#include <string>
#include <unordered_map>

struct TextureBinding {
    uint32_t slot = 0U;
    int width = 0;
    int height = 0;
    uint64_t address = 0ULL;
};

struct BlendState {
    bool enabled = false;
    uint32_t srcFactor = 1U;
    uint32_t dstFactor = 0U;
};

struct DrawCallState {
    uint32_t firstVertex = 0U;
    uint32_t vertexCount = 0U;
    uint32_t instanceCount = 0U;
};

struct ScissorRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

class GpuState {
public:
    GpuState() = default;
    GpuState(const GpuState& other);
    GpuState& operator=(const GpuState& other);
    void setViewport(int width, int height) { viewportWidth_ = width; viewportHeight_ = height; }
    void enqueueClear(uint32_t color);
    void enqueueDraw(int vertexCount, int instanceCount, uint32_t firstVertex = 0U);
    void endFrame();
    void bindShader(int shaderId);
    void setFramebuffer(int width, int height, const std::string& format, uint64_t address = 0ULL);

    void bindTexture(uint32_t slot, int width, int height, uint64_t address);
    void setBlendState(bool enabled, uint32_t srcFactor, uint32_t dstFactor);
    void setScissor(int x, int y, int width, int height);

    int viewportWidth() const { return viewportWidth_; }
    int viewportHeight() const { return viewportHeight_; }
    int boundShader() const { return boundShader_; }
    uint64_t frameCount() const { return frameCount_; }
    uint64_t drawCalls() const { return drawCalls_; }
    uint64_t clearCalls() const { return clearCalls_; }
      uint32_t lastClearColor() const { return lastClearColor_.load(std::memory_order_relaxed); }
      uint64_t totalVertices() const { return totalVertices_; }
      uint64_t totalInstances() const { return totalInstances_; }
    DrawCallState lastDraw() const { return lastDraw_; }
    BlendState blendState() const { return blendState_; }
    ScissorRect scissorRect() const { return scissor_; }
    bool hasTexture(uint32_t slot) const;
    TextureBinding getTexture(uint32_t slot) const;

private:
    int viewportWidth_ = 1280;
    int viewportHeight_ = 720;
    int boundShader_ = 0;
    int fbWidth_ = 1280;
    int fbHeight_ = 720;
    std::string fbFormat_ = "RGBA8";
    uint64_t fbAddress_ = 0ULL;

    uint64_t frameCount_ = 0ULL;
    uint64_t drawCalls_ = 0ULL;
    uint64_t clearCalls_ = 0ULL;
      std::atomic<uint32_t> lastClearColor_{0U};
      uint64_t totalVertices_ = 0ULL;
      uint64_t totalInstances_ = 0ULL;
      DrawCallState lastDraw_{};

    BlendState blendState_{};
    ScissorRect scissor_{0, 0, 1280, 720};
    std::unordered_map<uint32_t, TextureBinding> textures_;
};
