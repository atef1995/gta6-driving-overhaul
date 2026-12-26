#pragma once

#include <algorithm>
#include <cmath>

namespace drivingoverhaul {

// Brake strength and bias, ported from VISE's proven 1.0.2.1 brake assist.
struct BrakeConfig {
    float minStrength = 0.50f;
    float maxStrength = 3.00f;
    float minBias = -1.00f;
    float maxBias = 1.00f;
    float pedalFloor = 0.08f;
    float speedFloorMps = 1.5f;
    float handbrakeBias = -0.35f;
    float handbrakePedal = 0.45f;
    float handbrakeSpeed = 8.0f;
};

struct BrakeAssistOutput {
    bool active = false;
    float brakeAmount = 0.0f;     // VEHICLE::SET_VEHICLE_BRAKE
    float speedScale = 1.0f;      // velocity multiplier, 1 = untouched
    bool pulseHandbrake = false;  // rear-bias rotation entry
};

inline BrakeAssistOutput
computeBrakeAssist(float brakeInput, float throttleInput, float speedMps,
                   float strength, float bias, float dtSec,
                   const BrakeConfig& config = BrakeConfig{}) {
    BrakeAssistOutput out;

    const float safeStrength =
        std::isfinite(strength)
            ? std::clamp(strength, config.minStrength, config.maxStrength)
            : 1.0f;
    const float safeBias =
        std::isfinite(bias) ? std::clamp(bias, config.minBias, config.maxBias)
                            : 0.0f;
    const float safeSpeed =
        std::isfinite(speedMps) ? std::fmax(0.0f, speedMps) : 0.0f;
    const float dt =
        std::isfinite(dtSec) ? std::clamp(dtSec, 0.0f, 0.1f) : 0.0f;

    // On 1.0.2.1 pads the brake trigger can report as negative throttle.
    const float pedalBrake =
        std::isfinite(brakeInput) ? std::fmax(0.0f, brakeInput) : 0.0f;
    const float pedalFromThrottle =
        std::isfinite(throttleInput) ? std::fmax(0.0f, -throttleInput) : 0.0f;
    const float pedal =
        std::clamp(std::fmax(pedalBrake, pedalFromThrottle), 0.0f, 1.0f);

    if (pedal < config.pedalFloor || safeSpeed < config.speedFloorMps)
        return out;

    if (std::fabs(safeStrength - 1.0f) < 0.02f && std::fabs(safeBias) < 0.05f)
        return out;

    out.active = true;

    // Front bias adds a little stopping authority; rear bias trades it for
    // rotation, with a handbrake pulse at the extreme.
    const float biasStop = 1.0f + safeBias * 0.15f;
    out.brakeAmount = std::clamp(pedal * safeStrength * biasStop, 0.0f, 3.0f);

    if (safeStrength > 1.02f && dt > 0.0f) {
        // The brake input saturates at 1.0, so the extra strength is real
        // deceleration: bleed the velocity, never below 0.72 per tick.
        const float rate = (safeStrength - 1.0f) * biasStop * pedal * 2.2f;
        out.speedScale = std::clamp(std::exp(-rate * dt), 0.72f, 1.0f);
    }

    if (safeBias <= config.handbrakeBias && pedal >= config.handbrakePedal &&
        safeSpeed >= config.handbrakeSpeed)
        out.pulseHandbrake = true;

    return out;
}

}  // namespace drivingoverhaul
