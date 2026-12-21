#pragma once

// Longitudinal wheelspin from engine rpm versus road speed.
//
// The obvious signal is missing: _GET_VEHICLE_WHEEL_TRACTION
// (0x44D7211106D733B8) returns a constant 1.0 on 1.0.2.1, measured over a full
// telemetry log, so the traction-probe branch in assists.h can never fire. What
// is left is the gearbox itself: in one gear the ratio of engine rpm to road
// speed is fixed while the tyres grip, and rises the moment they break loose.
//
// The grip ratio has to be learned, because it depends on the car's gearing.
// Part throttle is the teaching signal; full throttle is where tyres light up,
// so a full-throttle sample must never become the reference.

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

inline constexpr int kSlipGearSlots = 32;
inline constexpr int kSlipGearOffset = 8;   // gear 0 lands in the middle
inline constexpr int kSlipLearnSamples = 3;

struct SlipRatioState {
    float baseline[kSlipGearSlots] = {};
    int samples[kSlipGearSlots] = {};
};

struct SlipRatioInput {
    int gear = 0;
    int firstGear = 0;
    float rpmShare = 0.0f;  // engine speed / redline, 0..1
    float speedKph = 0.0f;
    float throttle = 0.0f;  // driver demand, 0..1
};

inline int slipGearSlot(int gear) {
    const int slot = gear + kSlipGearOffset;
    if (slot < 0)
        return 0;
    if (slot >= kSlipGearSlots)
        return kSlipGearSlots - 1;
    return slot;
}

// Returns true when the tyres are spinning. Also learns, so call it every frame
// this is meaningful (seated, on the ground).
inline bool updateSlipRatio(SlipRatioState& state, const SlipRatioInput& in,
                            float trigger = 0.15f) {
    // Reverse, neutral and anything below first has no useful ratio.
    if (in.gear < in.firstGear)
        return false;

    // Below about 20 kph the clutch, the torque converter and gear changes all
    // move the ratio for honest reasons.
    if (!(in.speedKph > 20.0f) || !(in.rpmShare > 0.20f))
        return false;

    const float ratio = in.rpmShare / in.speedKph;
    if (!std::isfinite(ratio) || ratio <= 0.0f)
        return false;

    const int slot = slipGearSlot(in.gear);

    // Part throttle teaches the grip ratio: the lowest ratio seen in a gear is
    // the one that corresponds to the tyres hooking up.
    if (in.throttle < 0.85f) {
        if (state.samples[slot] == 0) {
            state.baseline[slot] = ratio;
            state.samples[slot] = 1;
        } else {
            if (ratio < state.baseline[slot])
                state.baseline[slot] = ratio;
            if (state.samples[slot] < kSlipLearnSamples * 10)
                ++state.samples[slot];
        }
    }

    if (state.samples[slot] < kSlipLearnSamples || state.baseline[slot] <= 0.0f)
        return false;
    if (!(in.throttle > 0.50f))
        return false;

    return ratio > state.baseline[slot] * (1.0f + trigger);
}

}  // namespace drivingoverhaul
