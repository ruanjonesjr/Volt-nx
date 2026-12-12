#pragma once
#include <cstdint>
#include <string>

void voltGameStart(const std::string& romPath, void* nativeWindow = nullptr);
void voltGameSetWindow(void* nativeWindow);
void voltGameStop();
bool voltGameIsRunning();
uint64_t voltGameFrameCount();
std::string voltGameStatusText();
