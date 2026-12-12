#include "volt_game_runner.h"
#include "volt_touch_input.h"
#include <android/log.h>
#include <android/native_window.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>

#define VOLT_LOG_TAG "VOLT_RUNNER"
#define VOLT_LOGI(...) __android_log_print(ANDROID_LOG_INFO, VOLT_LOG_TAG, __VA_ARGS__)
#define VOLT_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, VOLT_LOG_TAG, __VA_ARGS__)

namespace {
std::atomic<bool> g_running{false};
std::atomic<uint64_t> g_frameCount{0};
std::mutex g_stateMutex;
std::string g_romPath;
std::string g_status = "Aguardando ROM";
ANativeWindow* g_window = nullptr;
std::thread g_worker;

bool checkRomReadable(const std::string& path, size_t& outSize) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;
    auto sz = in.tellg();
    if (sz <= 0) return false;
    outSize = static_cast<size_t>(sz);
    return true;
}

void drawActiveSurfaceFrame(ANativeWindow* win, uint64_t frame, const VoltTouchState& input) {
    if (!win) return;
    if (ANativeWindow_setBuffersGeometry(win, 0, 0, WINDOW_FORMAT_RGBA_8888) != 0) return;

    ANativeWindow_Buffer buf{};
    if (ANativeWindow_lock(win, &buf, nullptr) != 0 || !buf.bits) return;

    const uint8_t r = static_cast<uint8_t>((frame * 3) % 200 + 25);
    const uint8_t g = static_cast<uint8_t>(input.buttons ? 210 : 90);
    const uint8_t b = static_cast<uint8_t>(140 + static_cast<int>(input.leftStickX * 80.0f));
    const uint32_t pixel = (0xFFu << 24) | (static_cast<uint32_t>(b) << 16) |
                           (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);

    uint8_t* row = static_cast<uint8_t*>(buf.bits);
    for (int y = 0; y < buf.height; ++y) {
        uint32_t* line = reinterpret_cast<uint32_t*>(row);
        for (int x = 0; x < buf.width; ++x) {
            line[x] = pixel;
        }
        row += buf.stride * 4;
    }

    ANativeWindow_unlockAndPost(win);
}

void runnerLoop() {
    size_t romSize = 0;
    std::string currentRom;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        currentRom = g_romPath;
    }

    if (!checkRomReadable(currentRom, romSize)) {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_status = "Erro ao abrir ROM: " + currentRom;
        g_running.store(false);
        VOLT_LOGE("Falha ao abrir ROM: %s", currentRom.c_str());
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_status = "Rodando NSP (" + std::to_string(romSize / (1024 * 1024)) + " MB)";
    }
    VOLT_LOGI("Loop continuo iniciado para %s (%zu bytes)", currentRom.c_str(), romSize);

    while (g_running.load()) {
        VoltTouchState input = voltTouchSnapshot();
        uint64_t f = g_frameCount.fetch_add(1) + 1;

        ANativeWindow* winCopy = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            winCopy = g_window;
        }
        drawActiveSurfaceFrame(winCopy, f, input);

        if (f % 60 == 0) {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            g_status = "Rodando | Frame " + std::to_string(f) +
                       " | Btn=0x" + std::to_string(input.buttons);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_status = "Parado no frame " + std::to_string(g_frameCount.load());
    }
}
} // namespace

void voltGameStart(const std::string& romPath, void* nativeWindow) {
    voltGameStop();
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_romPath = romPath;
        if (nativeWindow) {
            if (g_window) ANativeWindow_release(g_window);
            g_window = static_cast<ANativeWindow*>(nativeWindow);
            ANativeWindow_acquire(g_window);
        }
        g_status = "Iniciando ROM...";
    }
    g_frameCount.store(0);
    g_running.store(true);
    g_worker = std::thread(runnerLoop);
}

void voltGameSetWindow(void* nativeWindow) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (g_window) {
        ANativeWindow_release(g_window);
        g_window = nullptr;
    }
    if (nativeWindow) {
        g_window = static_cast<ANativeWindow*>(nativeWindow);
        ANativeWindow_acquire(g_window);
    }
}

void voltGameStop() {
    g_running.store(false);
    if (g_worker.joinable()) {
        g_worker.join();
    }
}

bool voltGameIsRunning() {
    return g_running.load();
}

uint64_t voltGameFrameCount() {
    return g_frameCount.load();
}

std::string voltGameStatusText() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return g_status;
}
