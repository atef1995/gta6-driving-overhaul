#pragma once

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

enum class LaunchState {
    Disabled = 0,
    Idle = 1,
    Armed = 2,
    Holding = 3,
    Launched = 4,
    Cancelled = 5
};

struct LaunchInput {
    bool enabled;
    bool inVehicle;
    float throttle;   // driver demand, 0..1
    float brake;      // LT / brake control, 0..1
    float speedMps;
    float rpmShare;      // engine speed / redline, 0..1
    float wheelTraction; // 0..1, NAN when unknown
};

struct LaunchConfig {
    float engageSpeedMps = 3.0f;    // arming only below ~11 km/h
    float pedalThreshold = 0.30f;   // trigger counts as pressed
    float targetRpm = 0.60f;        // held share of the redline
    float holdBand = 0.06f;         // area where the crackle cuts apply
    float popPeriodMs = 130.0f;     // crackle cadence
    float popLengthMs = 55.0f;      // width of each crackle cut
    float launchHoldSpeedMps = 16.0f; // a launch stays active up to this speed
    float launchTraction = 0.45f;   // below this wheel traction the launch trims
};

struct LaunchOutput {
    LaunchState state = LaunchState::Idle;
    float powerScale = 1.0f;        // 1 = stock torque, 0 = full cut
    bool pop = false;               // true on a crackle (fuel-cut) frame
};

// GTR-style launch control. With both pedals held at a standstill the engine is
// held on targetRpm by a bang-bang torque cut; every popPeriodMs a short extra
// cut makes the exhaust crackle. Releasing the brake while the throttle is still
// held launches, and the launch trims torque again whenever the driven wheels
// lose traction so the car pulls away instead of burning out. Releasing the
// throttle first cancels the launch, latched while the brake is held.
inline LaunchOutput computeLaunch(const LaunchInput& in, std::uint64_t nowMs,
                                  LaunchState previous = LaunchState::Idle,
                                  const LaunchConfig& config = LaunchConfig{}) {
    LaunchOutput out;

    if (!in.enabled || !in.inVehicle) {
        out.state = LaunchState::Disabled;
        return out;
    }

    const bool brakeHeld =
        std::isfinite(in.brake) && in.brake >= config.pedalThreshold;
    const bool throttleHeld =
        std::isfinite(in.throttle) && in.throttle >= config.pedalThreshold;
    const bool slow =
        std::isfinite(in.speedMps) && in.speedMps <= config.engageSpeedMps;

    // A launch is under way. It trims torque while the driven wheels are
    // spinning so the car pulls away instead of doing a burnout, and ends when
    // the driver lifts or the car is up to speed.
    if (previous == LaunchState::Launched) {
        if (!throttleHeld || !std::isfinite(in.speedMps) ||
            in.speedMps > config.launchHoldSpeedMps)
            return out;
        out.state = LaunchState::Launched;
        if (std::isfinite(in.wheelTraction) &&
            in.wheelTraction < config.launchTraction)
            out.powerScale = 0.0f;
        return out;
    }

    // A cancelled attempt stays cancelled while the brake is still held, so the
    // driver sees why nothing happened and can release the pedals and retry.
    if (previous == LaunchState::Cancelled && brakeHeld && !throttleHeld) {
        out.state = LaunchState::Cancelled;
        return out;
    }

    const bool wasHolding = previous == LaunchState::Holding ||
                            previous == LaunchState::Armed;

    // Brake released, throttle still held at a standstill: launch.
    if (wasHolding && !brakeHeld && throttleHeld && slow) {
        out.state = LaunchState::Launched;
        return out;
    }

    // Throttle released before the brake: cancel.
    if (wasHolding && brakeHeld && !throttleHeld) {
        out.state = LaunchState::Cancelled;
        return out;
    }

    if (!brakeHeld || !throttleHeld || !slow || !std::isfinite(in.rpmShare))
        return out;

    if (in.rpmShare < config.targetRpm - config.holdBand) {
        out.state = LaunchState::Armed;
        return out;
    }

    out.state = LaunchState::Holding;
    out.powerScale = in.rpmShare >= config.targetRpm ? 0.0f : 1.0f;

    const double phase = std::fmod(static_cast<double>(nowMs),
                                   static_cast<double>(config.popPeriodMs));
    if (phase < static_cast<double>(config.popLengthMs)) {
        out.powerScale = 0.0f;
        out.pop = true;
    }

    return out;
}

}  // namespace drivingoverhaul
