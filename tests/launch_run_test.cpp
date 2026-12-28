#include "launch_run.h"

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
    using drivingoverhaul::LaunchRunState;
    using drivingoverhaul::LaunchRunStep;
    using drivingoverhaul::updateLaunchRun;

    // Nothing happens until the launch starts, and an idle frame never reports
    // a run.
    LaunchRunStep idle = updateLaunchRun(LaunchRunState{}, false, 0.0f, 1000);
    CHECK(!idle.started);
    CHECK(!idle.finished);
    CHECK(!idle.state.active);

    // A launch starts on the first launching frame, at the speed it has then.
    LaunchRunState run;
    LaunchRunStep step = updateLaunchRun(run, true, 0.5f, 2000);
    CHECK(step.started);
    CHECK(step.state.active);
    CHECK(!step.finished);
    CHECK(step.state.distanceM == 0.0f);  // no interval yet
    run = step.state;

    // 60 km/h (16.67 m/s) reached 1.5 s after the start.
    step = updateLaunchRun(run, true, 16.7f, 3500);
    run = step.state;
    CHECK(std::fabs(run.timeTo60Kph - 1.5f) < 1e-4f);
    CHECK(run.timeTo100Kph < 0.0f);
    // 1.5 s at 16.7 m/s, integrated from the frame that reported the speed.
    CHECK(run.distanceM > 24.0f && run.distanceM < 26.0f);

    // 100 km/h (27.78 m/s) at 3.0 s; the mark is taken once and does not move.
    step = updateLaunchRun(run, true, 28.0f, 5000);
    run = step.state;
    CHECK(std::fabs(run.timeTo100Kph - 3.0f) < 1e-4f);
    step = updateLaunchRun(run, true, 30.0f, 5500);
    run = step.state;
    CHECK(std::fabs(run.timeTo100Kph - 3.0f) < 1e-4f);

    // Past 130 km/h the run ends with its numbers intact.
    step = updateLaunchRun(run, true, 37.0f, 6000);
    CHECK(step.finished);
    CHECK(!step.state.active);
    CHECK(std::fabs(step.state.timeTo100Kph - 3.0f) < 1e-4f);

    // A lift ends the run where it is, and a run that never reached 100 km/h
    // keeps -1 so the caller can print the 60 km/h mark instead.
    step = updateLaunchRun(LaunchRunState{}, true, 0.0f, 7000);
    run = step.state;
    step = updateLaunchRun(run, true, 10.0f, 7500);
    run = step.state;
    step = updateLaunchRun(run, false, 10.0f, 8000);
    CHECK(step.finished);
    CHECK(!step.state.active);
    CHECK(step.state.timeTo60Kph < 0.0f);
    CHECK(step.state.timeTo100Kph < 0.0f);

    // A second launch starts clean instead of inheriting the first one's marks.
    step = updateLaunchRun(step.state, true, 0.0f, 9000);
    CHECK(step.started);
    CHECK(step.state.timeTo100Kph < 0.0f);
    CHECK(step.state.distanceM == 0.0f);

    // Garbage speed cannot open or extend a run.
    step = updateLaunchRun(LaunchRunState{}, true, NAN, 10000);
    CHECK(!step.started);
    CHECK(!step.state.active);

    return failures == 0 ? 0 : 1;
}
