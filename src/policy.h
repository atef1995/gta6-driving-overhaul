#pragma once

namespace sportshifts {

struct ShiftInput {
    int engagedGear;
    int firstGear;
    float rpmShare;      // engine speed / redline, 0..1
    float throttle;      // driver demand, 0..1
    bool shiftUnderway;  // engaged != wanted, or at the limiter
};

inline bool shouldHoldGear(const ShiftInput& in) {
    if (in.shiftUnderway)
        return false;

    // Gear indices below "first" are reverse or neutral.
    if (in.engagedGear < in.firstGear)
        return false;

    // Off throttle means coasting; let the stock gearbox work.
    if (!(in.throttle >= 0.08f))
        return false;

    // Reject NaN/invalid RPM.
    if (!(in.rpmShare >= 0.0f))
        return false;

    float throttle = in.throttle;
    if (throttle > 1.0f)
        throttle = 1.0f;

    const float target = 0.32f + (0.85f - 0.32f) * throttle;
    return in.rpmShare < target;
}

}  // namespace sportshifts
