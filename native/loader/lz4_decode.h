#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

struct Lz4DecodeResult {
    bool ok = false;
    size_t bytesConsumed = 0;
    size_t bytesWritten = 0;
    std::string error;
};

Lz4DecodeResult decompressLz4Block(
    const uint8_t* src,
    size_t srcLen,
    uint8_t* dst,
    size_t dstCapacity);
