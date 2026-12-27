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
// Measured off the artwork: the printed 20-180 mph numbers sit at 243.7, 273.2,
// 301.8, 332.1, 364.2, 398.4, 427.9, 457.0 and 485.8 degrees, and the minor
// ticks either side continue the same 1.5 degrees per mph, so 0 extrapolates to
// 213.6 and the sweep ends at 485.8 (272 degrees). It is NOT 225..495 like the
// tacho beside it: the speedo is squeezed to leave room for the fuel gauge, so a
// copied 225..495 table drew every reading about 11 degrees - 7 mph - too high.
// Values above 360 are the sweep crossing twelve o'clock.
inline constexpr float kClusterSpeedMaxMph = 180.0f;
inline constexpr ScalePoint kClusterSpeedPoints[] = {
    {0.0f, 213.6f},   {20.0f, 243.7f},  {40.0f, 273.2f},  {60.0f, 301.8f},
    {80.0f, 332.1f},  {100.0f, 364.2f}, {120.0f, 398.4f}, {140.0f, 427.9f},
    {160.0f, 457.0f}, {180.0f, 485.8f},
};
inline constexpr float kClusterRpmMax = 8.0f;
inline constexpr ScalePoint kClusterRpmPoints[] = {
    {0.0f, 225.0f}, {4.0f, 360.0f}, {8.0f, 495.0f}};
// Fuel and coolant: three marks each, empty/cold left, full/hot right.
// Measured off the artwork: the E glyph sits at 281 degrees and the F glyph at
// 79, so the sweep ends at 439 rather than 470 — the old top angle drove the
// needle past the F mark once the tank was full.
inline constexpr ScalePoint kClusterFuelPoints[] = {
    {0.0f, 281.0f}, {0.5f, 360.0f}, {1.0f, 439.0f}};
inline constexpr ScalePoint kClusterTempPoints[] = {
    {0.0f, 250.0f}, {0.5f, 360.0f}, {1.0f, 470.0f}};

inline constexpr std::size_t kClusterSpeedPointCount =
    sizeof(kClusterSpeedPoints) / sizeof(kClusterSpeedPoints[0]);

inline constexpr DialScale kClusterSpeed{kClusterSpeedPoints,
                                         kClusterSpeedPointCount};
inline constexpr DialScale kClusterRpm{kClusterRpmPoints, 3};
inline constexpr DialScale kClusterFuel{kClusterFuelPoints, 3};
inline constexpr DialScale kClusterTemp{kClusterTempPoints, 3};

// --- AMG pair (dial_amg.png) ---------------------------------------------
// One picture carrying a 330 km/h speedometer and a 0-8 tacho. Measured off the
// speedo's printed numbers (230.9, 253.7, 278.7, 302.6, 325.7, 348.4, 371.5,
// 394.3, 416.7, 440.4, 465.7, 489.6 degrees for 0-330); the spacing drifts a few
// degrees either side of linear, which a three-point table cannot follow.
inline constexpr float kAmgSpeedMaxKmh = 330.0f;
inline constexpr ScalePoint kAmgSpeedPoints[] = {
    {0.0f, 230.9f},   {30.0f, 253.7f},  {60.0f, 278.7f},  {90.0f, 302.6f},
    {120.0f, 325.7f}, {150.0f, 348.4f}, {180.0f, 371.5f}, {210.0f, 394.3f},
    {240.0f, 416.7f}, {270.0f, 440.4f}, {300.0f, 465.7f}, {330.0f, 489.6f}};
inline constexpr float kAmgRpmMax = 8.0f;
inline constexpr ScalePoint kAmgRpmPoints[] = {
    {0.0f, 228.0f}, {4.0f, 358.0f}, {8.0f, 488.0f}};

inline constexpr std::size_t kAmgSpeedPointCount =
    sizeof(kAmgSpeedPoints) / sizeof(kAmgSpeedPoints[0]);

inline constexpr DialScale kAmgSpeed{kAmgSpeedPoints, kAmgSpeedPointCount};
inline constexpr DialScale kAmgRpm{kAmgRpmPoints, 3};

// The AMG2 cluster (1024 x 383 artwork, aspect 2.6736): a 330 km/h speedo on
// the left and a 0-8 tacho on the right, both printed with white labels. The
// tables are measured from those labels' pixel centroids, so the spacing is
// uneven by a few degrees (the artwork's own perspective) and the top of the
// dial sits past twelve o'clock.
//
// The speedo was once transcribed with the upper half a full label out of step
// (180 at the 180 mark but 210 at the 240 mark and 330 at 522 degrees), which
// drew every reading from about 180 km/h up a label - 30 km/h - fast while the
// digital readout on the same artwork showed the truth. Every entry below is the
// measured centroid of the number it is named after.
inline constexpr ScalePoint kAmg2SpeedPoints[] = {
    {0.0f, 226.8f},   {30.0f, 247.5f},  {60.0f, 271.0f},  {90.0f, 294.7f},
    {120.0f, 318.8f}, {150.0f, 344.4f}, {180.0f, 371.2f}, {210.0f, 397.4f},
    {240.0f, 422.6f}, {270.0f, 448.4f}, {300.0f, 473.3f}, {330.0f, 495.9f}};
inline constexpr ScalePoint kAmg2RpmPoints[] = {
    {0.0f, 234.2f}, {1.0f, 265.9f}, {2.0f, 297.5f},
    {3.0f, 329.0f}, {4.0f, 360.7f}, {5.0f, 392.6f},
    {6.0f, 421.1f}, {7.0f, 455.0f}, {8.0f, 487.2f}};

inline constexpr DialScale kAmg2Speed{kAmg2SpeedPoints, 12};
inline constexpr DialScale kAmg2Rpm{kAmg2RpmPoints, 9};

// --- Audi-style cluster (dial_audi.png) ------------------------------------
// A curved tacho with no needle: the scale is printed, so the sweep is drawn as a
// fill along it. The hub is below the visible screen (that is what makes the arc
// feel wide), which is why every angle below was fitted from the printed numbers'
// centroids rather than guessed: a circle through the eleven digits puts the hub
// at (0.4997, 0.9410) of the artwork and the radius at 0.2889 of its width.
// 9 and 10 are printed red, and the fill turns red at 9 too.
inline constexpr float kAudiHubX = 0.4997f;
inline constexpr float kAudiHubY = 0.9410f;
inline constexpr float kAudiRadius = 0.2889f;
inline constexpr float kAudiRedline = 9.0f;

inline constexpr ScalePoint kAudiRpmPoints[] = {
    {0.0f, 302.6f}, {1.0f, 313.8f}, {2.0f, 325.3f}, {3.0f, 336.9f},
    {4.0f, 347.8f}, {5.0f, 359.4f}, {6.0f, 370.8f}, {7.0f, 382.2f},
    {8.0f, 393.8f}, {9.0f, 404.9f}, {10.0f, 416.3f}};
inline constexpr std::size_t kAudiRpmPointCount =
    sizeof(kAudiRpmPoints) / sizeof(kAudiRpmPoints[0]);
inline constexpr DialScale kAudiRpm{kAudiRpmPoints, kAudiRpmPointCount};

// The fuel gauge on the right, read off the printed marks: empty is the 00 mark at
// 180 degrees and full is 100 at 25, sweeping the other way round from every dial
// in this file. It is deliberately NOT a DialScale - scaleAngle only carries
// ascending sweeps across twelve o'clock - so the fill angle is one expression in
// the draw code: 180 - 155 * level.
inline constexpr float kAudiFuelEmptyDeg = 180.0f;
inline constexpr float kAudiFuelFullDeg = 25.0f;

}  // namespace drivingoverhaul
