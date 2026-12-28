#include "brake_run.h"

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

int main() {
    using drivingoverhaul::brakeRunSeconds;
    using drivingoverhaul::BrakeRunState;
    using drivingoverhaul::BrakeRunStep;
    using drivingoverhaul::updateBrakeRun;

    // Braking below the start speed is ordinary driving, not a test.
    BrakeRunStep slow =
        updateBrakeRun(BrakeRunState{}, true, 20.0f, 1000);  // 72 km/h
    CHECK(!slow.started);
    CHECK(!slow.state.active);

    // No brake, no run.
    BrakeRunStep coasting =
        updateBrakeRun(BrakeRunState{}, false, 33.0f, 1000);  // 119 km/h
    CHECK(!coasting.started);

    // A stop from ~110 km/h starts at once and takes the starting speed.
    BrakeRunState run;
    BrakeRunStep step = updateBrakeRun(run, true, 30.5f, 2000);
    CHECK(step.started);
    CHECK(step.state.active);
    CHECK(std::fabs(step.state.startKph - 109.8f) < 0.1f);
    CHECK(step.state.distanceM == 0.0f);
    run = step.state;

    // Half a second later at 20 m/s: 10 m added.
    step = updateBrakeRun(run, true, 20.0f, 2500);
    run = step.state;
    CHECK(std::fabs(run.distanceM - 10.0f) < 0.01f);
    CHECK(!step.finished);

    // A stop accumulates distance from the speed samples it is fed, and ends
    // the frame the car is stopped.
    step = updateBrakeRun(run, true, 12.0f, 3000);
    run = step.state;
    step = updateBrakeRun(run, true, 4.0f, 3500);
    run = step.state;
    CHECK(!step.finished);
    step = updateBrakeRun(run, true, 0.0f, 4000);
    CHECK(step.finished);
    CHECK(step.completed);
    CHECK(!step.state.active);
    CHECK(std::fabs(step.state.distanceM - 18.0f) < 0.01f);
    CHECK(std::fabs(brakeRunSeconds(step.state, 4000) - 2.0f) < 1e-4f);

    // Lifting the pedal mid-stop ends the run as NOT completed, so the caller
    // does not report a half stop as a braking result.
    step = updateBrakeRun(BrakeRunState{}, true, 30.0f, 10000);
    run = step.state;
    step = updateBrakeRun(run, false, 15.0f, 10500);
    CHECK(step.finished);
    CHECK(!step.completed);
    CHECK(!step.state.active);

    // A new run starts clean.
    step = updateBrakeRun(step.state, true, 31.0f, 20000);
    CHECK(step.started);
    CHECK(step.state.distanceM == 0.0f);

    // Garbage speed cannot open a run.
    step = updateBrakeRun(BrakeRunState{}, true, NAN, 30000);
    CHECK(!step.started);
    CHECK(!step.state.active);

    // Seconds are -1 without a start, so a caller cannot print a bogus time.
    CHECK(brakeRunSeconds(BrakeRunState{}, 30000) < 0.0f);

    return failures == 0 ? 0 : 1;
}
