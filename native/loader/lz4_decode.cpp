#include "lz4_decode.h"
#include <cstring>

Lz4DecodeResult decompressLz4Block(
    const uint8_t* src,
    size_t srcLen,
    uint8_t* dst,
    size_t dstCapacity) {
    Lz4DecodeResult res;
    if (!src || !dst) {
        res.error = "Ponteiros nulos no buffer LZ4";
        return res;
    }

    size_t s = 0;
    size_t d = 0;

    while (s < srcLen) {
        uint8_t token = src[s++];
        size_t litLen = token >> 4;
        if (litLen == 15) {
            while (s < srcLen) {
                uint8_t ext = src[s++];
                litLen += ext;
                if (ext != 255) break;
            }
        }

        if (s + litLen > srcLen || d + litLen > dstCapacity) {
            res.error = "Estouro de buffer em literais LZ4";
            return res;
        }

        if (litLen > 0) {
            std::memcpy(dst + d, src + s, litLen);
            s += litLen;
            d += litLen;
        }

        if (s >= srcLen) {
            break;
        }

        if (s + 2 > srcLen) {
            res.error = "Offset LZ4 truncado";
            return res;
        }

        size_t offset = static_cast<size_t>(src[s]) |
                        (static_cast<size_t>(src[s + 1]) << 8);
        s += 2;

        if (offset == 0 || offset > d) {
            res.error = "Offset LZ4 invalido";
            return res;
        }

        size_t matchLen = (token & 0x0FU) + 4;
        if ((token & 0x0FU) == 15) {
            while (s < srcLen) {
                uint8_t ext = src[s++];
                matchLen += ext;
                if (ext != 255) break;
            }
        }

        if (d + matchLen > dstCapacity) {
            res.error = "Estouro de buffer em match LZ4";
            return res;
        }

        size_t matchPos = d - offset;
        for (size_t i = 0; i < matchLen; ++i) {
            dst[d++] = dst[matchPos++];
        }
    }

    res.ok = true;
    res.bytesConsumed = s;
    res.bytesWritten = d;
    return res;
}
