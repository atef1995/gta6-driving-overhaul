#pragma once

// Longitudinal wheelspin, measured from how engine rpm moves against road
// speed over a short window.
//
// Two things do NOT work on GTA VI 1.0.2.1, both measured:
//   - _GET_VEHICLE_WHEEL_TRACTION (0x44D7211106D733B8) returns a constant 1.0,
//     so a cut keyed on it never fires.
//   - The absolute rpm/road-speed ratio is load dependent: at full throttle it
//     sits 11-27% above the same gear's part-throttle ratio, in every gear, even
//     in top at 260 km/h where the car cannot be spinning. A reference ratio
//     learned at part throttle therefore reports spin during any hard pull.
//
// What does work is the differential: with grip, rpm and speed rise together, so
// their fractional changes over a window match. When the tyres break loose, rpm
// climbs faster than the road speed does. That comparison is self-calibrating,
// because the load offset cancels out of the difference.

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

inline constexpr float kSlipDefaultTrigger =
    0.06f;                                         // rpm outrunning speed by 6%
inline constexpr float kSlipSeveritySpan = 0.20f;  // window rate at full cut
inline constexpr std::uint64_t kSlipDefaultWindowMs = 400;

struct SlipRatioState {
    int lastGear = -1000;
    float anchorRpm = 0.0f;
    float anchorKph = 0.0f;
    std::uint64_t anchorMs = 0;
    bool armed = false;
    // Latched between windows so a spin that lasts seconds reports every frame
    // instead of blinking once per window.
    bool spinning = false;
    float severity = 0.0f;
};

struct SlipRatioInput {
    int gear = 0;
    int firstGear = 0;
    float rpmShare = 0.0f;  // engine speed / redline, 0..1
    float speedKph = 0.0f;
    float throttle = 0.0f;  // driver demand, 0..1
    std::uint64_t nowMs = 0;
};

struct SlipResult {
    bool spinning = false;
    // 0.0 at the trigger, 1.0 once rpm outruns speed by trigger +
    // kSlipSeveritySpan, so the assist can cut harder the worse the spin is.
    float severity = 0.0f;
};

inline float slipClamp01(float value) {
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

// Returns the spin state and severity. Call it every frame; it re-anchors on its
// own, so a spin that lasts seconds is reported on every window, not once.
inline SlipResult
updateSlipRatio(SlipRatioState& state, const SlipRatioInput& in,
                float trigger = kSlipDefaultTrigger,
                std::uint64_t windowMs = kSlipDefaultWindowMs) {
    SlipResult result;

    // Reverse, neutral and anything below first has no useful ratio.
    if (in.gear < in.firstGear) {
        state.armed = false;
        state.spinning = false;
        state.severity = 0.0f;
        state.lastGear = in.gear;
        return result;
    }

    // A gear change invalidates the window: the ratio steps for honest reasons.
    if (in.gear != state.lastGear) {
        state.lastGear = in.gear;
        state.armed = false;
        state.spinning = false;
        state.severity = 0.0f;
    }

    if (!state.armed) {
        if (!(in.speedKph > 20.0f) || !(in.rpmShare > 0.20f))
            return result;
        state.armed = true;
        state.anchorRpm = in.rpmShare;
        state.anchorKph = in.speedKph;
        state.anchorMs = in.nowMs;
        return result;
    }

    // Between windows the last verdict stands, so the assist and the lamp see a
    // steady state rather than a pulse every windowMs.
    result.spinning = state.spinning;
    result.severity = state.severity;

    if (in.rpmShare <= 0.0f || in.speedKph <= 0.0f)
        return result;
    if (in.nowMs < state.anchorMs || in.nowMs - state.anchorMs < windowMs)
        return result;

    const float rpmChange = (in.rpmShare - state.anchorRpm) / state.anchorRpm;
    const float speedChange = (in.speedKph - state.anchorKph) / state.anchorKph;

    // Rolling window: whatever the verdict, this sample becomes the new anchor.
    state.anchorRpm = in.rpmShare;
    state.anchorKph = in.speedKph;
    state.anchorMs = in.nowMs;

    // How much faster the engine is gaining than the road speed is. Grip keeps
    // this at zero; a lit-up tyre pushes it positive. The verdict replaces the
    // latch either way, so a spin ends as soon as a window comes back clean.
    state.spinning = false;
    state.severity = 0.0f;
    if (in.throttle > 0.50f && in.speedKph > 20.0f) {
        const float excess = rpmChange - speedChange;
        if (std::isfinite(excess) && excess > trigger) {
            state.spinning = true;
            state.severity =
                slipClamp01((excess - trigger) / kSlipSeveritySpan);
        }
    }

    result.spinning = state.spinning;
    result.severity = state.severity;
    return result;
}

}  // namespace drivingoverhaul
