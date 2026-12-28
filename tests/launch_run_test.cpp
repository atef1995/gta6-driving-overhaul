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
    using drivingoverhaul::launchTime100To200;
    using drivingoverhaul::updateLaunchRun;

    // Nothing happens until the launch starts, and an idle frame never reports
    // a run.
    LaunchRunStep idle =
        updateLaunchRun(LaunchRunState{}, false, false, 0.0f, 1000);
    CHECK(!idle.started);
    CHECK(!idle.finished);
    CHECK(!idle.state.active);

    // A launch starts on the first launching frame, at the speed it has then.
    LaunchRunState run;
    LaunchRunStep step = updateLaunchRun(run, true, true, 0.5f, 2000);
    CHECK(step.started);
    CHECK(step.state.active);
    CHECK(!step.finished);
    CHECK(step.state.distanceM == 0.0f);  // no interval yet
    run = step.state;

    // 60 km/h (16.67 m/s) reached 1.5 s after the start.
    step = updateLaunchRun(run, true, true, 16.7f, 3500);
    run = step.state;
    CHECK(std::fabs(run.timeTo60Kph - 1.5f) < 1e-4f);
    CHECK(run.timeTo100Kph < 0.0f);
    CHECK(run.distanceM > 24.0f && run.distanceM < 26.0f);

    // 100 km/h (27.78 m/s) at 3.0 s; the mark is taken once and does not move.
    step = updateLaunchRun(run, true, true, 28.0f, 5000);
    run = step.state;
    CHECK(std::fabs(run.timeTo100Kph - 3.0f) < 1e-4f);
    CHECK(launchTime100To200(run) < 0.0f);  // no 200 km/h yet
    step = updateLaunchRun(run, true, true, 30.0f, 5500);
    run = step.state;
    CHECK(std::fabs(run.timeTo100Kph - 3.0f) < 1e-4f);

    // 200 km/h (55.56 m/s) at 11.0 s: the rolling 100-200 is the difference,
    // not the time from the start.
    step = updateLaunchRun(run, false, true, 56.0f, 13000);
    run = step.state;
    CHECK(std::fabs(run.timeTo200Kph - 11.0f) < 1e-4f);
    CHECK(std::fabs(launchTime100To200(run) - 8.0f) < 1e-4f);
    CHECK(!step.finished);

    // Past 210 km/h the run ends with its numbers intact.
    step = updateLaunchRun(run, false, true, 59.0f, 14000);
    CHECK(step.finished);
    CHECK(!step.state.active);
    CHECK(std::fabs(step.state.timeTo100Kph - 3.0f) < 1e-4f);
    CHECK(std::fabs(launchTime100To200(step.state) - 8.0f) < 1e-4f);

    // The launch ends at ~58 km/h but the throttle stays down: the run keeps
    // going, which is the only way the 100 km/h mark is reachable at all.
    step = updateLaunchRun(LaunchRunState{}, true, true, 0.0f, 20000);
    run = step.state;
    step = updateLaunchRun(run, false, true, 16.0f, 20500);
    run = step.state;
    CHECK(!step.finished);
    CHECK(run.active);
    step = updateLaunchRun(run, false, true, 16.7f, 20800);
    run = step.state;
    CHECK(std::fabs(run.timeTo60Kph - 0.8f) < 1e-4f);
    step = updateLaunchRun(run, false, true, 28.0f, 22000);
    run = step.state;
    CHECK(std::fabs(run.timeTo100Kph - 2.0f) < 1e-4f);

    // Lifting ends the run where it is, and a run that never reached 200 km/h
    // keeps -1 for the rolling time so the caller prints only what it has.
    step = updateLaunchRun(run, false, false, 28.0f, 22500);
    CHECK(step.finished);
    CHECK(!step.state.active);
    CHECK(std::fabs(step.state.timeTo100Kph - 2.0f) < 1e-4f);
    CHECK(launchTime100To200(step.state) < 0.0f);

    // A second launch starts clean instead of inheriting the first one's marks.
    step = updateLaunchRun(step.state, true, true, 0.0f, 30000);
    CHECK(step.started);
    CHECK(step.state.timeTo100Kph < 0.0f);
    CHECK(step.state.timeTo200Kph < 0.0f);
    CHECK(step.state.timeTo60Kph < 0.0f);
    CHECK(step.state.distanceM == 0.0f);
    CHECK(launchTime100To200(step.state) < 0.0f);

    // Garbage speed cannot open or extend a run.
    step = updateLaunchRun(LaunchRunState{}, true, true, NAN, 40000);
    CHECK(!step.started);
    CHECK(!step.state.active);

    // The rolling time is a difference of marks, so a state with 200 km/h but
    // no 100 km/h cannot produce one.
    LaunchRunState half;
    half.active = true;
    half.timeTo200Kph = 5.0f;
    CHECK(launchTime100To200(half) < 0.0f);

    return failures == 0 ? 0 : 1;
}
