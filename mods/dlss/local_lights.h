#pragma once

#include <array>

namespace lego {
inline constexpr unsigned maxLocalLights = 8;
inline constexpr unsigned maxNativeProjectors = 4;

struct NativeSpotlight {
    std::array<float, 4> positionAndFalloff{};
    std::array<float, 4> colorAndFalloff{};
    std::array<float, 16> projection{};
    bool operator==(const NativeSpotlight &other) const {
        return positionAndFalloff == other.positionAndFalloff &&
               colorAndFalloff == other.colorAndFalloff && projection == other.projection;
    }
};

struct LocalLights {
    std::array<NativeSpotlight, maxLocalLights> spots{};
    unsigned count{};
};
} // namespace lego
