#pragma once

// Needle geometry for the picture-dial HUD style.
//
// The dial face is a bitmap, so the needle has to follow the scale as it is
// printed rather than a clean linear range: the inner km/h ring has 14 numbers,
// skips 100 and 200, and the whole sweep is only about 262 degrees. Guessing a
// start angle and sweep put the needle 10-15 km/h high at the top of the dial;
// these points are measured from the artwork itself.
//
// Angles are degrees clockwise from twelve o'clock. Values between two printed
// numbers are interpolated, which is what a real needle does anyway.

#include <cmath>
#include <cstddef>

namespace drivingoverhaul {

inline constexpr float kDialMaxKmh = 300.0f;
inline constexpr float kDialAspect = 1.7778f;  // 16:9, for the y correction

struct DialPoint {
    float kmh;
    float degFromTwelve;
};

// Measured from dial_m5.png: the angular centre of each printed inner label.
inline constexpr DialPoint kDialPoints[] = {
    {0.0f, 227.4f},   {20.0f, 246.1f},  {40.0f, 266.4f},  {60.0f, 286.6f},
    {80.0f, 307.4f},  {120.0f, 328.6f}, {140.0f, 349.7f}, {160.0f, 12.1f},
    {180.0f, 33.3f},  {220.0f, 58.8f},  {240.0f, 79.0f},  {260.0f, 97.8f},
    {280.0f, 114.6f}, {300.0f, 129.2f},
};
inline constexpr std::size_t kDialPointCount =
    sizeof(kDialPoints) / sizeof(kDialPoints[0]);

// Radians in screen space: 0 points right, positive turns clockwise.
inline float dialNeedleAngle(float kmh) {
    if (!std::isfinite(kmh) || kmh <= kDialPoints[0].kmh)
        return (kDialPoints[0].degFromTwelve - 90.0f) * 3.1415926535f / 180.0f;

    // The printed scale crosses twelve o'clock between 140 and 160. Table entries
    // from 160 upward therefore carry an extra turn, applied per endpoint rather
    // than to the result, so the sweep stays monotonic even across that crossing.
    auto unwrapped = [](std::size_t index) {
        return kDialPoints[index].degFromTwelve +
               (index >= 7 ? 360.0f : 0.0f);
    };

    float deg = unwrapped(kDialPointCount - 1);
    for (std::size_t i = 1; i < kDialPointCount; ++i) {
        if (kmh <= kDialPoints[i].kmh) {
            const float lowValue = kDialPoints[i - 1].kmh;
            const float highValue = kDialPoints[i].kmh;
            const float span = highValue - lowValue;
            const float t = span > 0.0f ? (kmh - lowValue) / span : 1.0f;
            deg = unwrapped(i - 1) + t * (unwrapped(i) - unwrapped(i - 1));
            break;
        }
    }
    return (deg - 90.0f) * 3.1415926535f / 180.0f;
}

}  // namespace drivingoverhaul
