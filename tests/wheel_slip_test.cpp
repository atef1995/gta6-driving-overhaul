#include "wheel_slip.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static drivingoverhaul::WheelSample wheel(float radius, float rotationSpeed,
                                          bool driven) {
    drivingoverhaul::WheelSample w;
    w.radius = radius;
    w.rotationSpeed = rotationSpeed;
    w.driven = driven;
    return w;
}

int main() {
    using drivingoverhaul::measureWheelSlip;
    using drivingoverhaul::WheelSlipInput;

    // No wheels read, or nothing driven: no verdict, so the caller keeps the
    // rpm/speed fallback instead of believing a zero.
    WheelSlipInput none;
    CHECK(!measureWheelSlip(none).measured);

    WheelSlipInput undrivenOnly;
    undrivenOnly.wheelCount = 4;
    undrivenOnly.groundSpeedMps = 10.0f;
    for (int i = 0; i < 4; ++i)
        undrivenOnly.wheels[i] = wheel(0.35f, 28.6f, false);
    const auto undriven = measureWheelSlip(undrivenOnly);
    CHECK(!undriven.measured);
    CHECK(!undriven.spinning);

    // Grip: wheel speed equals ground speed (0.35 m radius at 28.57 rad/s is
    // 10 m/s), so the ratio is zero and nothing cuts.
    WheelSlipInput grip;
    grip.wheelCount = 4;
    grip.groundSpeedMps = 10.0f;
    for (int i = 0; i < 4; ++i)
        grip.wheels[i] = wheel(0.35f, 28.5714f, i >= 2);
    const auto gripping = measureWheelSlip(grip);
    CHECK(gripping.measured);
    CHECK(gripping.drivenWheels == 2);  // rear-drive car
    CHECK(!gripping.spinning);
    CHECK(gripping.worstRatio < 0.001f);

    // 20% overspeed on a driven wheel is a spin, just past the trigger.
    WheelSlipInput slip;
    slip.wheelCount = 4;
    slip.groundSpeedMps = 10.0f;
    slip.wheels[0] = wheel(0.35f, 28.5714f, false);
    slip.wheels[1] = wheel(0.35f, 28.5714f, false);
    slip.wheels[2] = wheel(0.35f, 34.2857f, true);  // 12 m/s of wheel
    slip.wheels[3] = wheel(0.35f, 34.2857f, true);
    const auto spinning = measureWheelSlip(slip);
    CHECK(spinning.spinning);
    CHECK(spinning.severity > 0.0f && spinning.severity < 0.25f);

    // A burnout: 30 m/s of wheel at 10 m/s of road clamps to full severity.
    WheelSlipInput burnout = slip;
    burnout.wheels[2] = wheel(0.35f, 85.7143f, true);
    burnout.wheels[3] = wheel(0.35f, 85.7143f, true);
    const auto lit = measureWheelSlip(burnout);
    CHECK(lit.spinning);
    CHECK(lit.severity > 0.99f);

    // Only the worst driven wheel decides, so one lit tyre is enough.
    WheelSlipInput oneWheel = grip;
    oneWheel.wheels[2] = wheel(0.35f, 57.1428f, true);  // 20 m/s of wheel
    const auto partial = measureWheelSlip(oneWheel);
    CHECK(partial.spinning);
    CHECK(partial.severity > 0.5f);

    // An undriven wheel spinning (a locked front under braking, a wheel off
    // the road) must not make the assist cut the engine.
    WheelSlipInput frontSpin = grip;
    frontSpin.wheels[0] = wheel(0.35f, 85.7143f, false);
    frontSpin.wheels[1] = wheel(0.35f, 85.7143f, false);
    const auto frontOnly = measureWheelSlip(frontSpin);
    CHECK(frontOnly.measured);
    CHECK(!frontOnly.spinning);

    // Standing start: the road speed is near zero, so the divisor is floored
    // and a spinning wheel still reads as a spin instead of dividing by ~0.
    WheelSlipInput standing;
    standing.wheelCount = 2;
    standing.groundSpeedMps = 0.4f;
    standing.wheels[0] = wheel(0.35f, 17.1429f, true);  // 6 m/s of wheel
    standing.wheels[1] = wheel(0.35f, 17.1429f, true);
    const auto launch = measureWheelSlip(standing);
    CHECK(launch.spinning);
    CHECK(launch.severity > 0.99f);

    // Reverse: both sides are magnitudes, so backing up under grip is not a
    // spin and a spinning reverse wheel still is one.
    WheelSlipInput reverse;
    reverse.wheelCount = 2;
    reverse.groundSpeedMps = -5.0f;
    reverse.wheels[0] = wheel(0.35f, -14.2857f, true);
    reverse.wheels[1] = wheel(0.35f, -14.2857f, true);
    CHECK(!measureWheelSlip(reverse).spinning);
    reverse.wheels[0] = wheel(0.35f, -28.5714f, true);
    reverse.wheels[1] = wheel(0.35f, -28.5714f, true);
    CHECK(measureWheelSlip(reverse).spinning);

    // Garbage from the loader is ignored rather than cut on.
    WheelSlipInput garbage;
    garbage.wheelCount = 2;
    garbage.groundSpeedMps = 10.0f;
    garbage.wheels[0] = wheel(0.0f, 100.0f, true);  // no radius
    garbage.wheels[1] = wheel(0.35f, NAN, true);    // no rotation speed
    const auto junk = measureWheelSlip(garbage);
    CHECK(!junk.measured);
    CHECK(!junk.spinning);

    // A count past the array is clamped, not read out of bounds.
    WheelSlipInput tooMany;
    tooMany.wheelCount = 99;
    tooMany.groundSpeedMps = 10.0f;
    for (int i = 0; i < drivingoverhaul::kWheelSlipMaxWheels; ++i)
        tooMany.wheels[i] = wheel(0.35f, 28.5714f, true);
    const auto clamped = measureWheelSlip(tooMany);
    CHECK(clamped.measured);
    CHECK(clamped.drivenWheels == drivingoverhaul::kWheelSlipMaxWheels);
    CHECK(!clamped.spinning);

    return failures == 0 ? 0 : 1;
}
