#pragma once

#include <cstdint>

#include "types.h"

namespace drivingoverhaul {

struct HoodCamSetup {
    Vector3 offset;
    float fov;
};

inline HoodCamSetup hoodCamSetup() {
    // Vehicle-local: x right, y forward, z up.
    return HoodCamSetup{Vector3{0.0f, 1.05f, 0.82f}, 60.0f};
}

// GTA's JOAAT32. Kept pure so the camera hash is testable.
inline std::uint32_t joaat(const char* text) {
    std::uint32_t hash = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
         *p != 0; ++p) {
        hash += static_cast<std::uint32_t>(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p);
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    hash += hash << 15;
    return hash;
}

}  // namespace drivingoverhaul
