#include "assists.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static drivingoverhaul::AssistInput input(float throttle, float speed,
                                      float slip, float traction,
                                      bool onGround) {
    drivingoverhaul::AssistInput in;
    in.throttle = throttle;
    in.speedMps = speed;
    in.slipDegrees = slip;
    in.wheelTraction = traction;
    in.onGround = onGround;
    return in;
}

int main() {
    using drivingoverhaul::AssistMode;
    using drivingoverhaul::computeAssists;

    auto off = computeAssists(AssistMode::Off, AssistMode::Off,
                              input(0.9f, 2.0f, 20.0f, 0.10f, true));
    CHECK(off.powerScale == 1.0f);
    CHECK(off.stabilityForce == 0.0f);

    auto gameDefault = computeAssists(AssistMode::Default, AssistMode::Default,
                                      input(0.9f, 2.0f, 20.0f, 0.10f, true));
    CHECK(gameDefault.powerScale == 1.0f);
    CHECK(gameDefault.stabilityForce == 0.0f);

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
    CHECK(normalSc.stabilityForce > sportSc.stabilityForce);
    CHECK(sportSc.stabilityForce > 0.0f);
    CHECK(computeAssists(AssistMode::Off, AssistMode::Normal,
                         input(0.0f, 15.0f, 12.0f, 1.0f, false))
              .stabilityForce == 0.0f);
    CHECK(computeAssists(AssistMode::Off, AssistMode::Normal,
                         input(0.0f, 2.0f, 12.0f, 1.0f, true))
              .stabilityForce == 0.0f);
    CHECK(computeAssists(AssistMode::Off, AssistMode::Normal,
                         input(0.0f, 15.0f, 2.0f, 1.0f, true))
              .stabilityForce == 0.0f);

    CHECK(computeAssists(AssistMode::Default, AssistMode::Normal,
                         input(0.0f, 15.0f, 12.0f, 1.0f, true))
              .stabilityForce > 0.0f);

    return failures == 0 ? 0 : 1;
}
