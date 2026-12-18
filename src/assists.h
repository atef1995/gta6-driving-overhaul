#pragma once

#include <cmath>

namespace drivingoverhaul {

enum class AssistMode {
    Default = 0,
    Normal = 1,
    Sport = 2,
    Off = 3
};

struct AssistInput {
    float throttle;
    float speedMps;
    float slipDegrees;
    float wheelTraction;
    bool onGround;
    bool handbrake;
};

struct AssistOutput {
    float powerScale;
    float stabilityCut;
};

inline AssistMode assistModeFromInt(int value) {
    switch (value) {
    case 1:
        return AssistMode::Normal;
    case 2:
        return AssistMode::Sport;
    case 3:
        return AssistMode::Off;
    default:
        return AssistMode::Default;
    }
}

inline const char* assistModeName(AssistMode mode) {
    switch (mode) {
    case AssistMode::Normal:
        return "Normal";
    case AssistMode::Sport:
        return "Sport";
    case AssistMode::Off:
        return "Off";
    default:
        return "Default";
    }
}

inline float clamp01(float value) {
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

inline AssistOutput computeAssists(AssistMode tc, AssistMode sc,
                                   const AssistInput& in) {
    AssistOutput out{1.0f, 0.0f};

    // A handbrake pull is a deliberate request to rotate the car. TC/SC must
    // never fight it, otherwise the car snaps back to grip mid-slide.
    if (in.handbrake)
        return out;

    const float throttle = clamp01(in.throttle);

    if (tc != AssistMode::Off && tc != AssistMode::Default &&
        throttle > 0.25f) {
        const bool tractionKnown = std::isfinite(in.wheelTraction) &&
                                   in.wheelTraction >= 0.0f &&
                                   in.wheelTraction <= 1.25f;
        if (tractionKnown && in.wheelTraction <
                                 (tc == AssistMode::Normal ? 0.45f : 0.30f)) {
            out.powerScale = tc == AssistMode::Normal ? 0.25f : 0.60f;
        } else {
            const float launchSpeed = tc == AssistMode::Normal ? 12.0f : 6.0f;
            const float launchFloor = tc == AssistMode::Normal ? 0.45f : 0.65f;
            if (in.speedMps < launchSpeed && throttle > launchFloor)
                out.powerScale = tc == AssistMode::Normal ? 0.40f : 0.75f;
        }
    }

    // ESC does not add a fake grip force. It trims engine power when the car
    // is already sliding, which is the part a script can do without per-wheel
    // brakes. Handbrake and low speed are excluded above.
    if (sc != AssistMode::Off && sc != AssistMode::Default &&
        in.onGround && in.speedMps > 4.0f && std::isfinite(in.slipDegrees)) {
        const float threshold = sc == AssistMode::Normal ? 5.0f : 9.0f;
        if (in.slipDegrees > threshold) {
            const float t = clamp01((in.slipDegrees - threshold) / 18.0f);
            out.stabilityCut = t * (sc == AssistMode::Normal ? 1.0f : 0.55f);
        }
    }

    return out;
}

}  // namespace drivingoverhaul
