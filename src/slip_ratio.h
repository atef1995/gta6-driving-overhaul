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
// Two lessons from real telemetry:
//   - Part throttle is the teaching signal. Full throttle is where tyres light
//     up, so a full-throttle sample must never become the reference.
//   - The reference is the *median* of recent samples, not the minimum: one
//     frame of noise or a shift-point dip drags a minimum down and fakes a spin
//     for the rest of the session.

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

inline constexpr int kSlipGearSlots = 32;
inline constexpr int kSlipGearOffset = 8;  // gear 0 lands in the middle
inline constexpr int kSlipHistory = 15;    // samples per gear for the median
inline constexpr int kSlipLearnSamples = 5;
inline constexpr int kSlipStableFrames = 3;
// Excess over the reference at which the cut is as deep as it goes.
inline constexpr float kSlipSeveritySpan = 0.60f;

struct SlipRatioState {
    float history[kSlipGearSlots][kSlipHistory] = {};
    int count[kSlipGearSlots] = {};
    int next[kSlipGearSlots] = {};
    int lastGear = -1000;
    int stableFrames = 0;
};

struct SlipRatioInput {
    int gear = 0;
    int firstGear = 0;
    float rpmShare = 0.0f;  // engine speed / redline, 0..1
    float speedKph = 0.0f;
    float throttle = 0.0f;  // driver demand, 0..1
};

struct SlipResult {
    bool spinning = false;
    // 0.0 at the trigger, 1.0 once the excess reaches kSlipSeveritySpan, so the
    // assist can cut harder the worse the spin is instead of stepping onto one
    // fixed multiplier that a very powerful car simply ignores.
    float severity = 0.0f;
};

inline int slipGearSlot(int gear) {
    const int slot = gear + kSlipGearOffset;
    if (slot < 0)
        return 0;
    if (slot >= kSlipGearSlots)
        return kSlipGearSlots - 1;
    return slot;
}

inline float slipMedian(const float* values, int count) {
    if (count <= 0)
        return 0.0f;
    float sorted[kSlipHistory];
    const int n = count < kSlipHistory ? count : kSlipHistory;
    for (int i = 0; i < n; ++i)
        sorted[i] = values[i];
    for (int i = 1; i < n; ++i) {
        const float value = sorted[i];
        int j = i - 1;
        while (j >= 0 && sorted[j] > value) {
            sorted[j + 1] = sorted[j];
            --j;
        }
        sorted[j + 1] = value;
    }
    return (n % 2 == 1) ? sorted[n / 2]
                        : 0.5f * (sorted[n / 2 - 1] + sorted[n / 2]);
}

inline float slipClamp01(float value) {
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

// Returns the spin state and severity. Also learns, so call it every frame this
// is meaningful (seated, on the ground).
inline SlipResult updateSlipRatio(SlipRatioState& state, const SlipRatioInput& in,
                                  float trigger = 0.15f) {
    SlipResult result;

    // Reverse, neutral and anything below first has no useful ratio.
    if (in.gear < in.firstGear) {
        state.lastGear = in.gear;
        state.stableFrames = 0;
        return result;
    }

    if (in.gear == state.lastGear) {
        if (state.stableFrames < 1000)
            ++state.stableFrames;
    } else {
        state.lastGear = in.gear;
        state.stableFrames = 1;
    }

    // Below about 20 kph the clutch, the torque converter and gear changes all
    // move the ratio for honest reasons.
    if (!(in.speedKph > 20.0f) || !(in.rpmShare > 0.20f))
        return result;

    const float ratio = in.rpmShare / in.speedKph;
    if (!std::isfinite(ratio) || ratio <= 0.0f)
        return result;

    const int slot = slipGearSlot(in.gear);

    // Part throttle teaches the grip ratio, and only once the gear has stopped
    // changing: the frames either side of a shift carry the wrong ratio.
    if (in.throttle <= 0.85f && state.stableFrames >= kSlipStableFrames) {
        state.history[slot][state.next[slot]] = ratio;
        state.next[slot] = (state.next[slot] + 1) % kSlipHistory;
        if (state.count[slot] < kSlipHistory)
            ++state.count[slot];
    }

    if (state.count[slot] < kSlipLearnSamples)
        return result;
    if (!(in.throttle > 0.50f))
        return result;

    const float reference = slipMedian(state.history[slot], state.count[slot]);
    if (reference <= 0.0f)
        return result;

    const float excess = ratio / reference - 1.0f;
    if (excess <= trigger)
        return result;

    result.spinning = true;
    result.severity = slipClamp01((excess - trigger) / kSlipSeveritySpan);
    return result;
}

}  // namespace drivingoverhaul
