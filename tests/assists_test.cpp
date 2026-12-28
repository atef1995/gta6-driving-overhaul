#include "assists.h"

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

static drivingoverhaul::AssistInput input(float throttle, float speed,
                                          float slip, float traction,
                                          bool onGround,
                                          bool handbrake = false) {
    drivingoverhaul::AssistInput in;
    in.throttle = throttle;
    in.speedMps = speed;
    in.slipDegrees = slip;
    in.wheelTraction = traction;
    in.onGround = onGround;
    in.handbrake = handbrake;
    return in;
}

int main() {
    using drivingoverhaul::AssistMode;
    using drivingoverhaul::computeAssists;

    auto off = computeAssists(AssistMode::Off, AssistMode::Off,
                              input(0.9f, 2.0f, 20.0f, 0.10f, true));
    CHECK(off.powerScale == 1.0f);
    CHECK(off.stabilityCut == 0.0f);

    auto gameDefault = computeAssists(AssistMode::Default, AssistMode::Default,
                                      input(0.9f, 2.0f, 20.0f, 0.10f, true));
    CHECK(gameDefault.powerScale == 1.0f);
    CHECK(gameDefault.stabilityCut == 0.0f);

    auto normalTc = computeAssists(AssistMode::Normal, AssistMode::Off,
                                   input(0.8f, 12.0f, 0.0f, 0.20f, true));
    auto sportTc = computeAssists(AssistMode::Sport, AssistMode::Off,
                                  input(0.8f, 12.0f, 0.0f, 0.20f, true));
    CHECK(normalTc.powerScale < sportTc.powerScale);
    CHECK(sportTc.powerScale < 1.0f);

    auto normalLaunch = computeAssists(AssistMode::Normal, AssistMode::Off,
                                       input(0.8f, 3.0f, 0.0f, NAN, true));
    auto sportLaunch = computeAssists(AssistMode::Sport, AssistMode::Off,
                                      input(0.8f, 3.0f, 0.0f, NAN, true));
    CHECK(normalLaunch.powerScale < sportLaunch.powerScale);
    CHECK(sportLaunch.powerScale < 1.0f);

    auto normalSc = computeAssists(AssistMode::Off, AssistMode::Normal,
                                   input(0.0f, 15.0f, 12.0f, 1.0f, true));
    auto sportSc = computeAssists(AssistMode::Off, AssistMode::Sport,
                                  input(0.0f, 15.0f, 12.0f, 1.0f, true));
    CHECK(normalSc.stabilityCut > sportSc.stabilityCut);
    CHECK(sportSc.stabilityCut > 0.0f);
    CHECK(computeAssists(AssistMode::Off, AssistMode::Normal,
                         input(0.0f, 15.0f, 12.0f, 1.0f, false))
              .stabilityCut == 0.0f);
    CHECK(computeAssists(AssistMode::Off, AssistMode::Normal,
                         input(0.0f, 2.0f, 12.0f, 1.0f, true))
              .stabilityCut == 0.0f);
    CHECK(computeAssists(AssistMode::Off, AssistMode::Normal,
                         input(0.0f, 15.0f, 2.0f, 1.0f, true))
              .stabilityCut == 0.0f);

    CHECK(computeAssists(AssistMode::Default, AssistMode::Normal,
                         input(0.0f, 15.0f, 12.0f, 1.0f, true))
              .stabilityCut > 0.0f);

    // Handbrake must bypass both systems so a slide can happen.
    auto handbrake = computeAssists(AssistMode::Normal, AssistMode::Normal,
                                    input(1.0f, 2.0f, 30.0f, 0.0f, true, true));
    CHECK(handbrake.powerScale == 1.0f);
    CHECK(handbrake.stabilityCut == 0.0f);

    // Wheelspin from the rpm/speed ratio is a TC trigger on its own: the
    // traction probe returns a constant on 1.0.2.1, so this is the branch that
    // works at speed.
    {
        auto spinning = input(1.0f, 60.0f, 0.0f, 1.0f, true);
        spinning.wheelspin = true;
        // Just past the trigger: a light trim, not the configured depth. The
        // deep cut here cost 0.25 s to 100 km/h and 0.55 s through 100-200 on a
        // car that was not in trouble, which is what this curve fixes.
        CHECK(computeAssists(AssistMode::Normal, AssistMode::Off, spinning)
                  .powerScale > 0.80f);
        CHECK(computeAssists(AssistMode::Normal, AssistMode::Off, spinning)
                  .powerScale < 0.90f);
        CHECK(computeAssists(AssistMode::Sport, AssistMode::Off, spinning)
                  .powerScale > 0.80f);
        CHECK(computeAssists(AssistMode::Off, AssistMode::Off, spinning)
                  .powerScale == 1.0f);
        CHECK(computeAssists(AssistMode::Default, AssistMode::Off, spinning)
                  .powerScale == 1.0f);

        auto handbrakeSpin = spinning;
        handbrakeSpin.handbrake = true;
        CHECK(computeAssists(AssistMode::Normal, AssistMode::Off, handbrakeSpin)
                  .powerScale == 1.0f);

        auto idleSpin = input(0.10f, 60.0f, 0.0f, 1.0f, true);
        idleSpin.wheelspin = true;
        CHECK(computeAssists(AssistMode::Normal, AssistMode::Off, idleSpin)
                  .powerScale == 1.0f);

        // The cut deepens with the severity of the spin, down to the configured
        // depth at a full burnout; Sport stays the looser setting.
        auto hardSpin = spinning;
        hardSpin.slipSeverity = 1.0f;
        CHECK(computeAssists(AssistMode::Normal, AssistMode::Off, hardSpin)
                  .powerScale <= 0.26f);
        CHECK(computeAssists(AssistMode::Sport, AssistMode::Off, hardSpin)
                  .powerScale >= 0.59f);

        // Halfway up the curve is halfway between the trim and the depth.
        auto halfSpin = spinning;
        halfSpin.slipSeverity = 0.5f;
        CHECK(computeAssists(AssistMode::Normal, AssistMode::Off, halfSpin)
                  .powerScale > 0.50f);
        CHECK(computeAssists(AssistMode::Normal, AssistMode::Off, halfSpin)
                  .powerScale < 0.60f);
    }

    // Dashboard lamps: lit only while the assist is actually intervening, and
    // only in Normal or Sport. Default (untouched game behaviour) and Off show
    // nothing, which is what the real car does.
    using drivingoverhaul::AssistLamp;
    using drivingoverhaul::assistLamp;
    CHECK(assistLamp(AssistMode::Normal, true) == AssistLamp::Active);
    CHECK(assistLamp(AssistMode::Sport, true) == AssistLamp::Active);
    CHECK(assistLamp(AssistMode::Normal, false) == AssistLamp::Standby);
    CHECK(assistLamp(AssistMode::Sport, false) == AssistLamp::Standby);
    CHECK(assistLamp(AssistMode::Off, true) == AssistLamp::Off);
    CHECK(assistLamp(AssistMode::Default, true) == AssistLamp::Off);

    // The flash is a square wave at a readable rate: half the period on.
    CHECK(drivingoverhaul::lampFlashOn(0));
    CHECK(!drivingoverhaul::lampFlashOn(90));
    CHECK(drivingoverhaul::lampFlashOn(180));

    // A cut that pulses frame to frame must still read as one intervention, so
    // the lamp holds for 250 ms after the last frame it was cutting.
    CHECK(drivingoverhaul::lampLit(true, 1000, 1000));
    CHECK(drivingoverhaul::lampLit(false, 1100, 1000));
    CHECK(drivingoverhaul::lampLit(false, 1249, 1000));
    CHECK(!drivingoverhaul::lampLit(false, 1250, 1000));
    CHECK(!drivingoverhaul::lampLit(false, 5000, 0));

    // The aids are for machines that put power through wheels. A helicopter is
    // seated and still gets no traction or stability control: its whole flight
    // vector reads as slip the moment the nose pitches down, and cutting power
    // there stops the player climbing.
    CHECK(drivingoverhaul::assistsApplyToVehicle(true, true));
    CHECK(!drivingoverhaul::assistsApplyToVehicle(true, false));
    CHECK(!drivingoverhaul::assistsApplyToVehicle(false, true));
    CHECK(!drivingoverhaul::assistsApplyToVehicle(false, false));

    return failures == 0 ? 0 : 1;
}
