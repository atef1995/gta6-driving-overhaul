#pragma once

// Needle geometry for the picture-dial HUD styles.
//
// A dial face is a bitmap, so its needle has to follow the scale as printed:
// where each number sits, which is not always a clean linear range (the M5 dial
// skips 100 and 200, the cluster's sweep differs per gauge). Every scale is a
// short table of measured positions, interpolated between neighbours, and the
// angles are degrees clockwise from twelve o'clock, which is how they were read
// off the artwork.
//
// Keep the maths here so the plugin only converts to screen radians, and so the
// tables can be tested without a game or an image.

#include <cmath>
#include <cstddef>

namespace drivingoverhaul {

inline constexpr float kDialAspect = 1.7778f;  // 16:9, for the y correction
inline constexpr float kPi = 3.1415926535f;

struct ScalePoint {
    float value;
    float degFromTwelve;
};

struct DialScale {
    const ScalePoint* points;
    std::size_t count;
};

// Radians in screen space: 0 points right, positive turns clockwise. Values
// below the first point or above the last clamp to that end. Angles are left
// unwrapped (a sweep past twelve o'clock keeps counting) so callers can blend
// them between frames.
inline float scaleAngle(const DialScale& scale, float value) {
    if (scale.count == 0)
        return 0.0f;
    if (!std::isfinite(value) || value <= scale.points[0].value)
        return (scale.points[0].degFromTwelve - 90.0f) * kPi / 180.0f;

    // Table entries may legitimately sit past 360 (a sweep that crosses twelve
    // o'clock is written as 360+ so the table stays monotonic). Add the turn for
    // any entry that wrapped back below the first one.
    auto unwrapped = [&](std::size_t index) {
        const float deg = scale.points[index].degFromTwelve;
        return deg < scale.points[0].degFromTwelve ? deg + 360.0f : deg;
    };

    float deg = unwrapped(scale.count - 1);
    for (std::size_t i = 1; i < scale.count; ++i) {
        if (value <= scale.points[i].value) {
            const float low = scale.points[i - 1].value;
            const float high = scale.points[i].value;
            const float t = high > low ? (value - low) / (high - low) : 1.0f;
            deg = unwrapped(i - 1) + t * (unwrapped(i) - unwrapped(i - 1));
            break;
        }
    }
    return (deg - 90.0f) * kPi / 180.0f;
}

// --- M5 dial (dial_m5.png) ------------------------------------------------
// Inner km/h scale: 14 printed numbers, skips 100 and 200, sweep ~262 degrees.
inline constexpr float kDialMaxKmh = 300.0f;
inline constexpr ScalePoint kDialPoints[] = {
    {0.0f, 227.4f},   {20.0f, 246.1f},  {40.0f, 266.4f},  {60.0f, 286.6f},
    {80.0f, 307.4f},  {120.0f, 328.6f}, {140.0f, 349.7f}, {160.0f, 372.1f},
    {180.0f, 393.3f}, {220.0f, 418.8f}, {240.0f, 439.0f}, {260.0f, 457.8f},
    {280.0f, 474.6f}, {300.0f, 489.2f},
};
inline constexpr std::size_t kDialPointCount =
    sizeof(kDialPoints) / sizeof(kDialPoints[0]);

// Radians in screen space for a speed in km/h on the M5 dial.
inline float dialNeedleAngle(float kmh) {
    return scaleAngle(DialScale{kDialPoints, kDialPointCount}, kmh);
}

// --- Wide cluster (dial_cluster.png) --------------------------------------
// Measured off the artwork: 0 at the bottom left, full scale at the bottom
// right, 270 degrees of sweep through the top. Values above 360 are the sweep
// crossing twelve o'clock.
inline constexpr float kClusterSpeedMaxMph = 180.0f;
inline constexpr ScalePoint kClusterSpeedPoints[] = {
    {0.0f, 225.0f}, {90.0f, 360.0f}, {180.0f, 495.0f}};
inline constexpr float kClusterRpmMax = 8.0f;
inline constexpr ScalePoint kClusterRpmPoints[] = {
    {0.0f, 225.0f}, {4.0f, 360.0f}, {8.0f, 495.0f}};
// Fuel and coolant: three marks each, empty/cold left, full/hot right.
inline constexpr ScalePoint kClusterFuelPoints[] = {
    {0.0f, 250.0f}, {0.5f, 360.0f}, {1.0f, 470.0f}};
inline constexpr ScalePoint kClusterTempPoints[] = {
    {0.0f, 250.0f}, {0.5f, 360.0f}, {1.0f, 470.0f}};

inline constexpr DialScale kClusterSpeed{kClusterSpeedPoints, 3};
inline constexpr DialScale kClusterRpm{kClusterRpmPoints, 3};
inline constexpr DialScale kClusterFuel{kClusterFuelPoints, 3};
inline constexpr DialScale kClusterTemp{kClusterTempPoints, 3};

// --- AMG pair (dial_amg.png) ---------------------------------------------
// One picture carrying a 330 km/h speedometer and a 0-8 tacho. Ray overlays on
// the artwork put both zeroes at 228 degrees and both ends at 488, so the two
// scales share one shape and only the top value differs.
inline constexpr float kAmgSpeedMaxKmh = 330.0f;
inline constexpr ScalePoint kAmgSpeedPoints[] = {
    {0.0f, 228.0f}, {165.0f, 358.0f}, {330.0f, 488.0f}};
inline constexpr float kAmgRpmMax = 8.0f;
inline constexpr ScalePoint kAmgRpmPoints[] = {
    {0.0f, 228.0f}, {4.0f, 358.0f}, {8.0f, 488.0f}};

inline constexpr DialScale kAmgSpeed{kAmgSpeedPoints, 3};
inline constexpr DialScale kAmgRpm{kAmgRpmPoints, 3};

}  // namespace drivingoverhaul
