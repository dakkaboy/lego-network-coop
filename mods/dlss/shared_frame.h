#pragma once
#include <cstdint>

namespace lego {
// Legacy D3D9Ex shared handles on Windows are 32-bit values in both processes.
// The sender must finish writing its GPU resources before submitting a frame.
struct SharedFrame {
    std::uint32_t version, size;
    std::uint32_t adapterLow;
    std::int32_t adapterHigh;
    std::uint32_t color, depth, motion, output;
    std::uint32_t inputWidth, inputHeight, outputWidth, outputHeight;
    float jitterX, jitterY;
    std::uint32_t resetHistory;
};
static_assert(sizeof(SharedFrame) == 60);
}
