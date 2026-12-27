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

// --- Check-engine light ----------------------------------------------------
// The game hands back engine health on a 0..1000 scale: a new car reads 1000,
// a shot-up one a few hundred, and 0 or below means the engine is dead. The
// light comes on once 15% of the engine is gone, which is late enough that a
// scratchy paint job does not leave it lit for a whole session.
inline constexpr float kEngineHealthFull = 1000.0f;
inline constexpr float kEngineWarnShare = 0.85f;

// Whatever the native hands back, reduced to the share of a full engine. GTA V
// reports the 0..1000 health scale, but this build's value has not been confirmed
// and a 0..1 share is just as likely; anything above 1.5 can only be the big
// scale, so both are accepted rather than lighting the lamp on every car.
inline float engineHealthShare(float health) {
    if (!(health == health))
        return 0.0f;
    return health > 1.5f ? health / kEngineHealthFull : health;
}

inline bool engineWarnOn(float health) {
    // A failed read arrives as NaN; a warning light stuck on because a native
    // returned nothing is worse than a warning light that misses a frame.
    if (!(health == health))
        return false;
    return engineHealthShare(health) < kEngineWarnShare;
}

}  // namespace drivingoverhaul
