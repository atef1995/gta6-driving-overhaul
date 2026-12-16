#pragma once

namespace drivingoverhaul {

struct ShiftInput {
    int engagedGear;
    int firstGear;
    float rpmShare;      // engine speed / redline, 0..1
    float throttle;      // driver demand, 0..1
    bool shiftUnderway;  // engaged != wanted, or at the limiter
};

struct ShiftConfig {
    float minRpm;
    float maxRpm;
    float throttleFloor;
    bool holdFirstGear;
};

constexpr ShiftConfig kDefaultConfig{0.32f, 0.85f, 0.08f, false};

inline bool shouldHoldGear(const ShiftInput& in,
                           const ShiftConfig& config = kDefaultConfig) {
    if (in.shiftUnderway)
        return false;

    // Gear indices below "first" are reverse or neutral.
    if (in.engagedGear < in.firstGear)
        return false;

    // The game engages the clutch from first gear at a standstill; holding
    // first is opt-in because it can prevent the car from pulling away.
    if (!config.holdFirstGear && in.engagedGear == in.firstGear)
        return false;

    // Off throttle means coasting; let the stock gearbox work.
    if (!(in.throttle >= config.throttleFloor))
        return false;

    // Reject NaN/invalid RPM.
    if (!(in.rpmShare >= 0.0f))
        return false;

    float throttle = in.throttle;
    if (throttle > 1.0f)
        throttle = 1.0f;

    const float target =
        config.minRpm + (config.maxRpm - config.minRpm) * throttle;
    return in.rpmShare < target;
}

}  // namespace drivingoverhaul
