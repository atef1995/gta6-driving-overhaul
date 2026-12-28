#pragma once

// Longitudinal wheelspin, measured from the wheels themselves.
//
// ViceHook's `vehicleWheels` (0.29.2+) reports each wheel's radius and rotation
// speed, so a driven wheel's road speed is rotationSpeed * radius. Comparing
// that with the car's ground speed is a direct slip ratio: grip keeps the two
// equal, a lit-up tyre turns faster than the road goes. That replaces two
// workarounds that exist because the old signals lie:
//   - _GET_VEHICLE_WHEEL_TRACTION (0x44D7211106D733B8) returns a constant 1.0,
//     so a cut keyed on it never fires.
//   - The rpm/road-speed differential (slip_ratio.h) is honest but needs a
//     window, a gear and 20 km/h before it can say anything, so a launch
//     burnout is invisible to it.
// The differential stays as the fallback for a loader without `vehicleWheels`.

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

inline constexpr int kWheelSlipMaxWheels = 8;
// 12% overspeed is already a spinning tyre; grip holds this near zero.
inline constexpr float kWheelSlipTrigger = 0.12f;
// Severity reaches 1.0 at 57% overspeed, which is a burnout.
inline constexpr float kWheelSlipSpan = 0.45f;
// The divisor never goes below this, so a standstill burnout reads as a large
// slip instead of dividing by nothing.
inline constexpr float kWheelSlipMinGroundMps = 2.0f;

struct WheelSample {
    float radius = 0.0f;         // metres
    float rotationSpeed = 0.0f;  // radians per second, signed
    bool driven = false;         // the engine puts drive through this wheel
};

struct WheelSlipInput {
    int wheelCount = 0;
    WheelSample wheels[kWheelSlipMaxWheels] = {};
    float groundSpeedMps = 0.0f;
};

struct WheelSlipResult {
    // False means "no verdict": no driven wheel was readable, so the caller
    // keeps whatever other signal it has instead of believing a zero.
    bool measured = false;
    bool spinning = false;
    // 0.0 at the trigger, 1.0 once the worst driven wheel is spinning 57%
    // faster than the road, so the assist can cut harder the worse it is.
    float severity = 0.0f;
    float worstRatio = 0.0f;
    int drivenWheels = 0;
};

inline float wheelSlipClamp01(float value) {
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

// Reads the driven wheels only: a locked or spinning undriven wheel is not the
// engine's fault and must not make the assist cut power.
inline WheelSlipResult measureWheelSlip(const WheelSlipInput& in,
                                        float trigger = kWheelSlipTrigger,
                                        float span = kWheelSlipSpan) {
    WheelSlipResult result;
    if (!std::isfinite(in.groundSpeedMps) || in.wheelCount <= 0)
        return result;

    const float ground = std::fabs(in.groundSpeedMps);
    const float divisor =
        ground > kWheelSlipMinGroundMps ? ground : kWheelSlipMinGroundMps;
    const int count = in.wheelCount > kWheelSlipMaxWheels ? kWheelSlipMaxWheels
                                                          : in.wheelCount;

    for (int i = 0; i < count; ++i) {
        const WheelSample& wheel = in.wheels[i];
        if (!wheel.driven || !std::isfinite(wheel.radius) ||
            !std::isfinite(wheel.rotationSpeed) || wheel.radius <= 0.0f)
            continue;
        ++result.drivenWheels;
        // A wheel's road speed is its circumference per revolution, so radius
        // times the angular rate. Sign follows the direction of travel, which
        // is why both sides are compared as magnitudes.
        const float wheelSpeed = std::fabs(wheel.rotationSpeed * wheel.radius);
        const float ratio = (wheelSpeed - ground) / divisor;
        if (ratio > result.worstRatio)
            result.worstRatio = ratio;
    }

    if (result.drivenWheels <= 0)
        return result;

    result.measured = true;
    if (result.worstRatio > trigger) {
        result.spinning = true;
        result.severity =
            wheelSlipClamp01((result.worstRatio - trigger) / span);
    }
    return result;
}

}  // namespace drivingoverhaul
