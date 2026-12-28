#pragma once

#include <cmath>
#include <cstdint>

namespace drivingoverhaul {

enum class AssistMode { Default = 0, Normal = 1, Sport = 2, Off = 3 };

struct AssistInput {
    float throttle;
    float speedMps;
    float slipDegrees;
    float wheelTraction;
    bool onGround;
    bool handbrake;
    // Longitudinal wheelspin, measured outside from the rpm/speed ratio (see
    // slip_ratio.h): the traction probe is a constant on 1.0.2.1, so this is the
    // only signal that catches a car spinning its tyres at speed.
    bool wheelspin = false;
    // How far past the spin trigger the tyres are, 0..1. The cut deepens with
    // it, because one fixed multiplier is ignored by a car that spins anyway.
    float slipSeverity = 0.0f;
};

struct AssistConfig {
    float tcCutNormal = 0.25f;
    float tcCutSport = 0.60f;
    float scSlipNormal = 5.0f;
    float scSlipSport = 9.0f;
};

// The torque a spin just past the trigger gets. A light trim stops the spin
// growing without throwing away the whole run; the configured depth is only
// reached at a full burnout. Measured: cutting to 0.25 at the trigger cost
// 0.25 s to 100 km/h and 0.55 s through 100-200 on a car with grip.
inline constexpr float kTcTriggerCut = 0.85f;

// How much torque stability control may take at full cut, and how far past the
// slip threshold that takes. Measured at 0.35/18 deg the assist fired on 31% of
// moving frames but trimmed only 15% of torque on average and 35% at most, which
// is why a sliding car felt like nothing was helping. A slide is already a
// problem, so this one may cut hard.
inline constexpr float kStabilityMaxCut = 0.55f;
inline constexpr float kStabilitySeverityDeg = 12.0f;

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

// Dashboard lamp states: Off (nothing to show), Standby (armed but not working),
// Active (correcting the car right now).
enum class AssistLamp { Off = 0, Standby = 1, Active = 2 };

// Default means "the game's own behaviour", which this plugin never changes, so
// it has no lamp; Off is switched off; only Normal and Sport can light up.
inline AssistLamp assistLamp(AssistMode mode, bool intervening) {
    if (mode != AssistMode::Normal && mode != AssistMode::Sport)
        return AssistLamp::Off;
    return intervening ? AssistLamp::Active : AssistLamp::Standby;
}

// Square wave for a lit lamp: on for the first half of every period. 90 ms is
// about 5.5 flashes a second, close to the TC lamp on a real dashboard.
inline bool lampFlashOn(std::uint64_t nowMs, std::uint64_t periodMs = 90) {
    if (periodMs == 0)
        return true;
    return ((nowMs / periodMs) % 2) == 0;
}

// A lamp stays lit for a moment after the assist stops cutting. The traction
// probe flickers frame to frame at speed, and without the hold the lamp reads as
// "off" exactly when the car is spinning hardest.
inline bool lampLit(bool intervening, std::uint64_t nowMs,
                    std::uint64_t lastActiveMs, std::uint64_t holdMs = 250) {
    if (intervening)
        return true;
    if (lastActiveMs == 0 || nowMs < lastActiveMs)
        return false;
    return nowMs - lastActiveMs < holdMs;
}

inline float clamp01(float value) {
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

inline AssistOutput
computeAssists(AssistMode tc, AssistMode sc, const AssistInput& in,
               const AssistConfig& config = AssistConfig{}) {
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
        if (tractionKnown &&
            in.wheelTraction < (tc == AssistMode::Normal ? 0.45f : 0.30f)) {
            out.powerScale = tc == AssistMode::Normal ? config.tcCutNormal
                                                      : config.tcCutSport;
        } else if (in.wheelspin) {
            // The cut has to match the spin. The wheel signal fires on a 12%
            // overspeed, and giving that the deepest cut was measured to cost
            // 0.25 s to 100 km/h and 0.55 s through 100-200 on a car that was
            // not actually in trouble. So the trigger gets a light cut and only
            // a full burnout reaches the configured depth.
            const float base = tc == AssistMode::Normal ? config.tcCutNormal
                                                        : config.tcCutSport;
            const float severity = clamp01(in.slipSeverity);
            out.powerScale = kTcTriggerCut - (kTcTriggerCut - base) * severity;
        } else {
            const float launchSpeed = tc == AssistMode::Normal ? 12.0f : 6.0f;
            const float launchFloor = tc == AssistMode::Normal ? 0.45f : 0.65f;
            if (in.speedMps < launchSpeed && throttle > launchFloor)
                out.powerScale = tc == AssistMode::Normal
                                     ? config.tcCutNormal + 0.15f
                                     : config.tcCutSport + 0.15f;
        }
    }

    // ESC does not add a fake grip force. It trims engine power when the car
    // is already sliding, which is the part a script can do without per-wheel
    // brakes. Handbrake and low speed are excluded above.
    if (sc != AssistMode::Off && sc != AssistMode::Default && in.onGround &&
        in.speedMps > 4.0f && std::isfinite(in.slipDegrees)) {
        const float threshold =
            sc == AssistMode::Normal ? config.scSlipNormal : config.scSlipSport;
        if (in.slipDegrees > threshold) {
            const float t =
                clamp01((in.slipDegrees - threshold) / kStabilitySeverityDeg);
            out.stabilityCut = t * (sc == AssistMode::Normal ? 1.0f : 0.55f);
        }
    }

    return out;
}

// Traction and stability control exist to stop a car's driven wheels breaking
// traction. In a helicopter or plane the "slip" this code measures is the whole
// aircraft: the nose pitches down, the flight vector stops matching the body's
// forward axis, the assist reads that as a slide and cuts power while the player
// is trying to climb. So the aids only run for a machine that puts power through
// wheels, which the game reports directly (and is the only vehicle-class signal
// this build exposes).
inline bool assistsApplyToVehicle(bool seated, bool wheeled) {
    return seated && wheeled;
}

}  // namespace drivingoverhaul
