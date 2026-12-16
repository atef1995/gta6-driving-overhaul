#pragma once

#include <cmath>

namespace sportshifts {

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
};

struct AssistOutput {
    float powerScale;
    float stabilityForce;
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
    const float throttle = clamp01(in.throttle);

    if (tc != AssistMode::Off && tc != AssistMode::Default &&
        throttle > 0.25f) {
        const bool tractionKnown = std::isfinite(in.wheelTraction) &&
                                   in.wheelTraction >= 0.0f &&
                                   in.wheelTraction <= 1.25f;
        if (tractionKnown) {
            const float threshold = tc == AssistMode::Normal ? 0.45f : 0.30f;
            if (in.wheelTraction < threshold)
                out.powerScale = tc == AssistMode::Normal ? 0.55f : 0.80f;
        } else {
            const float speedLimit = tc == AssistMode::Normal ? 8.0f : 4.0f;
            const float throttleFloor = tc == AssistMode::Normal ? 0.55f : 0.70f;
            if (in.speedMps < speedLimit && throttle > throttleFloor)
                out.powerScale = tc == AssistMode::Normal ? 0.70f : 0.90f;
        }
    }

    if (sc != AssistMode::Off && sc != AssistMode::Default &&
        in.onGround && in.speedMps > 4.0f && std::isfinite(in.slipDegrees)) {
        const float threshold = sc == AssistMode::Normal ? 4.0f : 8.0f;
        if (in.slipDegrees > threshold) {
            const float t = clamp01((in.slipDegrees - threshold) / 18.0f);
            out.stabilityForce = t * (sc == AssistMode::Normal ? 1.0f : 0.5f);
        }
    }

    return out;
}

}  // namespace sportshifts
