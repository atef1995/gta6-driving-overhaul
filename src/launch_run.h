#pragma once

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

// A launch, timed. The point is comparison: the grip setting and the traction
// cut are judged on the same car and the same road, and "it felt better" is not
// a measurement. The run starts when the launch does (the brake coming up) and
// keeps timing while the throttle stays down, past the end of launch control
// itself — launch control hands the car back at ~58 km/h, well below the marks,
// so a run that stopped with the launch would never reach one.
//
// Two marks, because they answer different questions: 0-100 is the launch (how
// much wheelspin the tyres gave away), 100-200 is the pull once the car is
// rolling, where traction control is no longer the story and torque is.
struct LaunchRunState {
    bool active = false;
    std::uint64_t startMs = 0;
    std::uint64_t lastMs = 0;
    float distanceM = 0.0f;
    // -1 until reached: a run that never gets to a mark must say so rather than
    // print a zero that looks like an instant launch. The 100-200 time is the
    // difference between the last two, so it exists only once both are set.
    float timeTo60Kph = -1.0f;
    float timeTo100Kph = -1.0f;
    float timeTo200Kph = -1.0f;
};

struct LaunchRunStep {
    LaunchRunState state;
    bool started = false;   // this frame began a run
    bool finished = false;  // this frame ended it
};

inline constexpr float kLaunchMark60Kph = 60.0f / 3.6f;    // 16.67 m/s
inline constexpr float kLaunchMark100Kph = 100.0f / 3.6f;  // 27.78 m/s
inline constexpr float kLaunchMark200Kph = 200.0f / 3.6f;  // 55.56 m/s
// Past the last mark, so the run ends with its numbers already taken.
inline constexpr float kLaunchRunEndKph = 210.0f;

// The rolling 100-200 time, or -1 until both marks have been passed.
inline float launchTime100To200(const LaunchRunState& state) {
    if (state.timeTo100Kph < 0.0f || state.timeTo200Kph < 0.0f)
        return -1.0f;
    return state.timeTo200Kph - state.timeTo100Kph;
}

// One frame of the measurement. `launching` starts a run; `throttleHeld` keeps
// it going after launch control has ended, and lifting ends it where it is.
inline LaunchRunStep updateLaunchRun(LaunchRunState state, bool launching,
                                     bool throttleHeld, float speedMps,
                                     std::uint64_t nowMs) {
    LaunchRunStep step;
    step.state = state;

    if (!std::isfinite(speedMps)) {
        if (state.active) {
            step.state.active = false;
            step.finished = true;
        }
        return step;
    }

    if (!state.active) {
        if (!launching)
            return step;
        step.state = LaunchRunState{};
        step.state.active = true;
        step.state.startMs = nowMs;
        step.state.lastMs = nowMs;
        step.started = true;
    }

    // The first frame has no interval yet, so it adds no distance.
    const std::uint64_t sinceLastMs = nowMs - step.state.lastMs;
    step.state.lastMs = nowMs;
    if (sinceLastMs > 0 && sinceLastMs < 2000) {
        step.state.distanceM +=
            speedMps * static_cast<float>(sinceLastMs) / 1000.0f;
    }

    const float elapsedMs = static_cast<float>(nowMs - step.state.startMs);
    if (step.state.timeTo60Kph < 0.0f && speedMps >= kLaunchMark60Kph)
        step.state.timeTo60Kph = elapsedMs / 1000.0f;
    if (step.state.timeTo100Kph < 0.0f && speedMps >= kLaunchMark100Kph)
        step.state.timeTo100Kph = elapsedMs / 1000.0f;
    if (step.state.timeTo200Kph < 0.0f && speedMps >= kLaunchMark200Kph)
        step.state.timeTo200Kph = elapsedMs / 1000.0f;

    if (!throttleHeld || speedMps * 3.6f >= kLaunchRunEndKph) {
        step.state.active = false;
        step.finished = true;
    }
    return step;
}

}  // namespace drivingoverhaul
