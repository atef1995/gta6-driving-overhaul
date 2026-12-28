#include "launch_control.h"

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

static drivingoverhaul::LaunchInput input(bool enabled, bool inVehicle,
                                          float throttle, float brake,
                                          float speed, float rpm,
                                          float traction = 1.0f) {
    drivingoverhaul::LaunchInput in{};
    in.enabled = enabled;
    in.inVehicle = inVehicle;
    in.throttle = throttle;
    in.brake = brake;
    in.speedMps = speed;
    in.rpmShare = rpm;
    in.wheelTraction = traction;
    return in;
}

int main() {
    using drivingoverhaul::computeLaunch;
    using drivingoverhaul::LaunchState;

    // Feature off, or not in a car: never touch torque.
    auto off = computeLaunch(input(false, true, 1.0f, 1.0f, 0.0f, 0.6f), 0);
    CHECK(off.state == LaunchState::Disabled);
    CHECK(off.powerScale == 1.0f);

    auto noCar = computeLaunch(input(true, false, 1.0f, 1.0f, 0.0f, 0.6f), 0);
    CHECK(noCar.state == LaunchState::Disabled);
    CHECK(noCar.powerScale == 1.0f);

    // Enabled, driving: idle, no cut.
    auto moving = computeLaunch(input(true, true, 0.0f, 0.0f, 20.0f, 0.4f), 0);
    CHECK(moving.state == LaunchState::Idle);
    CHECK(moving.powerScale == 1.0f);

    // Both pedals, below the launch RPM: armed, engine free to rev up.
    auto armed = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.40f), 0);
    CHECK(armed.state == LaunchState::Armed);
    CHECK(armed.powerScale == 1.0f);

    // At the target: holding, fuel cut. now=0 is inside the crackle window.
    auto holding = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.60f), 0,
                                 LaunchState::Armed);
    CHECK(holding.state == LaunchState::Holding);
    CHECK(holding.powerScale == 0.0f);
    CHECK(holding.pop);

    // Between windows the limiter alone still cuts once the target is reached.
    auto limiter = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.60f),
                                 100, LaunchState::Holding);
    CHECK(limiter.state == LaunchState::Holding);
    CHECK(limiter.powerScale == 0.0f);
    CHECK(!limiter.pop);

    // Inside the hold band but under the target: crackle cut inside the window,
    // free revving outside it.
    auto bandPop = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.57f), 10,
                                 LaunchState::Holding);
    CHECK(bandPop.state == LaunchState::Holding);
    CHECK(bandPop.powerScale == 0.0f);
    CHECK(bandPop.pop);

    auto bandFree = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.57f),
                                  100, LaunchState::Holding);
    CHECK(bandFree.state == LaunchState::Holding);
    CHECK(bandFree.powerScale == 1.0f);
    CHECK(!bandFree.pop);

    // Releasing LT (brake) while RT (throttle) is still held launches the car.
    auto launched = computeLaunch(input(true, true, 1.0f, 0.0f, 0.0f, 0.60f), 0,
                                  LaunchState::Holding);
    CHECK(launched.state == LaunchState::Launched);
    CHECK(launched.powerScale == 1.0f);

    // Launch also works from the armed (below-target) state.
    auto launchedEarly = computeLaunch(
        input(true, true, 1.0f, 0.0f, 1.0f, 0.35f), 0, LaunchState::Armed);
    CHECK(launchedEarly.state == LaunchState::Launched);
    CHECK(launchedEarly.powerScale == 1.0f);

    // The launch keeps full power while throttle is held and the car is slow.
    auto launching = computeLaunch(input(true, true, 1.0f, 0.0f, 2.0f, 0.80f),
                                   0, LaunchState::Launched);
    CHECK(launching.state == LaunchState::Launched);
    CHECK(launching.powerScale == 1.0f);

    // During the launch, wheelspin trims torque so the car pulls away instead
    // of burning out; grip and the end of the launch leave power at 1.
    auto spinning =
        computeLaunch(input(true, true, 1.0f, 0.0f, 8.0f, 0.80f, 0.20f), 0,
                      LaunchState::Launched);
    CHECK(spinning.state == LaunchState::Launched);
    CHECK(spinning.powerScale == 0.0f);

    auto gripping =
        computeLaunch(input(true, true, 1.0f, 0.0f, 8.0f, 0.80f, 0.90f), 0,
                      LaunchState::Launched);
    CHECK(gripping.state == LaunchState::Launched);
    CHECK(gripping.powerScale == 1.0f);

    auto unknownTraction =
        computeLaunch(input(true, true, 1.0f, 0.0f, 8.0f, 0.80f, NAN), 0,
                      LaunchState::Launched);
    CHECK(unknownTraction.powerScale == 1.0f);

    auto lifting =
        computeLaunch(input(true, true, 0.0f, 0.0f, 8.0f, 0.80f, 0.20f), 0,
                      LaunchState::Launched);
    CHECK(lifting.state == LaunchState::Idle);

    // Once the car is away, the launch state ends and assists get control back.
    auto done = computeLaunch(input(true, true, 1.0f, 0.0f, 20.0f, 0.80f), 0,
                              LaunchState::Launched);
    CHECK(done.state == LaunchState::Idle);
    CHECK(done.powerScale == 1.0f);

    // Releasing RT first cancels the launch.
    auto cancelled = computeLaunch(input(true, true, 0.0f, 1.0f, 0.0f, 0.60f),
                                   0, LaunchState::Holding);
    CHECK(cancelled.state == LaunchState::Cancelled);
    CHECK(cancelled.powerScale == 1.0f);

    // Cancelled stays latched while the brake is held.
    auto stillCancelled = computeLaunch(
        input(true, true, 0.0f, 1.0f, 0.0f, 0.20f), 0, LaunchState::Cancelled);
    CHECK(stillCancelled.state == LaunchState::Cancelled);

    // Releasing the brake clears the latch.
    auto cleared = computeLaunch(input(true, true, 0.0f, 0.0f, 0.0f, 0.20f), 0,
                                 LaunchState::Cancelled);
    CHECK(cleared.state == LaunchState::Idle);

    // Pressing RT again after a cancel re-arms instead of launching.
    auto rearmed = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.30f), 0,
                                 LaunchState::Cancelled);
    CHECK(rearmed.state == LaunchState::Armed);

    // Garbage inputs must not arm the system.
    auto nanBrake = computeLaunch(input(true, true, 1.0f, NAN, 0.0f, 0.60f), 0);
    CHECK(nanBrake.state == LaunchState::Idle);
    auto nanRpm = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, NAN), 0);
    CHECK(nanRpm.state == LaunchState::Idle);
    CHECK(nanRpm.powerScale == 1.0f);

    // Custom target respected.
    drivingoverhaul::LaunchConfig high;
    high.targetRpm = 0.75f;
    auto highArmed = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.60f),
                                   1000, LaunchState::Armed, high);
    CHECK(highArmed.state == LaunchState::Armed);
    auto highHolding = computeLaunch(input(true, true, 1.0f, 1.0f, 0.0f, 0.75f),
                                     1000, LaunchState::Holding, high);
    CHECK(highHolding.state == LaunchState::Holding);
    CHECK(highHolding.powerScale == 0.0f);

    // Launch grip: the car's own low-speed traction loss, scaled down while a
    // launch is held. NAN means "write nothing", so a stock car is never touched.
    using drivingoverhaul::launchGripValue;
    CHECK(std::isnan(launchGripValue(0.70f, 0.45f, false)));
    CHECK(std::isnan(launchGripValue(NAN, 0.45f, true)));
    CHECK(std::isnan(launchGripValue(0.0f, 0.45f, true)));
    CHECK(std::isnan(launchGripValue(-1.0f, 0.45f, true)));
    CHECK(std::isnan(launchGripValue(0.70f, 1.00f, true)));
    CHECK(std::isnan(launchGripValue(0.70f, 1.20f, true)));
    CHECK(std::isnan(launchGripValue(0.70f, NAN, true)));

    const float grip = launchGripValue(0.70f, 0.45f, true);
    CHECK(std::isfinite(grip));
    CHECK(std::fabs(grip - 0.315f) < 1e-5f);

    // Clamped into the range the loader accepts (over 0, under 10).
    CHECK(std::fabs(launchGripValue(0.10f, 0.10f, true) - 0.05f) < 1e-5f);
    CHECK(std::fabs(launchGripValue(20.0f, 0.90f, true) - 9.0f) < 1e-5f);

    return failures == 0 ? 0 : 1;
}
