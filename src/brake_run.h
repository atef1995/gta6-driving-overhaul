#pragma once

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

// A stop, timed. The brake settings are the same problem the launch grip had:
// "brake strength 1.50" means nothing without a distance to compare against, and
// a stop from 100 km/h on the same road is the honest measurement.
//
// The run starts the moment the brake pedal goes down above 95 km/h, integrates
// distance until the car is stopped, and is discarded if the pedal comes up
// before that (a lift is not a brake test).
struct BrakeRunState {
    bool active = false;
    std::uint64_t startMs = 0;
    std::uint64_t lastMs = 0;
    float startKph = 0.0f;
    float distanceM = 0.0f;
};

struct BrakeRunStep {
    BrakeRunState state;
    bool started = false;
    bool finished = false;
    // True only when the car actually stopped: a run that was lifted keeps its
    // distance but must not be reported as a braking result.
    bool completed = false;
};

inline constexpr float kBrakeRunStartKph = 95.0f;
inline constexpr float kBrakeRunStopKph = 2.0f;
// A stop that took less than this is a misread speed, not a stop.
inline constexpr float kBrakeRunMinSeconds = 0.4f;

inline BrakeRunStep updateBrakeRun(BrakeRunState state, bool braking,
                                   float speedMps, std::uint64_t nowMs) {
    BrakeRunStep step;
    step.state = state;

    if (!std::isfinite(speedMps)) {
        if (state.active) {
            step.state.active = false;
            step.finished = true;
        }
        return step;
    }
    const float kph = std::fabs(speedMps) * 3.6f;

    if (!state.active) {
        if (!braking || kph < kBrakeRunStartKph)
            return step;
        step.state = BrakeRunState{};
        step.state.active = true;
        step.state.startMs = nowMs;
        step.state.lastMs = nowMs;
        step.state.startKph = kph;
        step.started = true;
    }

    const std::uint64_t sinceLastMs = nowMs - step.state.lastMs;
    step.state.lastMs = nowMs;
    if (sinceLastMs > 0 && sinceLastMs < 2000) {
        step.state.distanceM +=
            std::fabs(speedMps) * static_cast<float>(sinceLastMs) / 1000.0f;
    }

    if (kph <= kBrakeRunStopKph) {
        step.state.active = false;
        step.finished = true;
        step.completed = true;
        return step;
    }
    if (!braking) {
        step.state.active = false;
        step.finished = true;
        step.completed = false;
    }
    return step;
}

// Seconds from the start of the run to NOW, for the summary line.
inline float brakeRunSeconds(const BrakeRunState& state, std::uint64_t nowMs) {
    if (state.startMs == 0 || nowMs < state.startMs)
        return -1.0f;
    return static_cast<float>(nowMs - state.startMs) / 1000.0f;
}

}  // namespace drivingoverhaul
