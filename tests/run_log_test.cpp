#include "run_log.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static drivingoverhaul::RunRecord run(float t100, float t100to200, float grip,
                                      float rpm) {
    drivingoverhaul::RunRecord r;
    r.timeTo100Kph = t100;
    r.time100To200 = t100to200;
    r.grip = grip;
    r.launchRpm = rpm;
    r.distanceM = 90.0f;
    r.driveMode = 1;
    r.tcMode = 1;
    return r;
}

int main() {
    using drivingoverhaul::addRun;
    using drivingoverhaul::clearRunLog;
    using drivingoverhaul::RunLog;

    RunLog log;
    CHECK(log.count == 0);
    CHECK(!log.has100);
    CHECK(!log.has100to200);

    // A run that produced no number is not a run: a launch lifted before the
    // first mark must not inflate the count.
    auto none = addRun(log, run(-1.0f, -1.0f, 0.45f, 0.6f));
    CHECK(!none.recorded);
    CHECK(log.count == 0);

    // The first real run becomes both bests.
    auto first = addRun(log, run(3.30f, 8.20f, 0.45f, 0.60f));
    CHECK(first.recorded);
    CHECK(first.newBest100);
    CHECK(first.newBest100to200);
    CHECK(log.count == 1);
    CHECK(log.has100 && log.has100to200);
    CHECK(log.best100.timeTo100Kph == 3.30f);
    CHECK(log.best100to200.time100To200 == 8.20f);

    // A slower run changes nothing but is counted.
    auto slower = addRun(log, run(3.40f, 8.30f, 1.00f, 0.60f));
    CHECK(slower.recorded);
    CHECK(!slower.newBest100);
    CHECK(!slower.newBest100to200);
    CHECK(log.count == 2);
    CHECK(log.best100.timeTo100Kph == 3.30f);
    CHECK(log.best100.grip == 0.45f);

    // A better launch replaces the 0-100 best *with its own settings*, which is
    // the whole point of keeping the record rather than the number.
    auto better = addRun(log, run(3.18f, 8.60f, 1.00f, 0.85f));
    CHECK(better.newBest100);
    CHECK(!better.newBest100to200);
    CHECK(log.best100.timeTo100Kph == 3.18f);
    CHECK(log.best100.grip == 1.00f);
    CHECK(log.best100.launchRpm == 0.85f);
    CHECK(log.best100to200.time100To200 == 8.20f);  // untouched
    CHECK(log.best100to200.grip == 0.45f);

    // A better rolling pull replaces the other best, from a different run.
    auto rolling = addRun(log, run(3.50f, 7.90f, 0.45f, 0.60f));
    CHECK(!rolling.newBest100);
    CHECK(rolling.newBest100to200);
    CHECK(log.best100to200.time100To200 == 7.90f);
    CHECK(log.best100.timeTo100Kph == 3.18f);

    // A tie keeps the earlier run, so the log does not churn.
    auto tie = addRun(log, run(3.18f, 7.90f, 0.10f, 0.60f));
    CHECK(!tie.newBest100);
    CHECK(!tie.newBest100to200);
    CHECK(log.best100.grip == 1.00f);

    // A run with only a rolling time can still be a run.
    RunLog partial;
    auto only200 = addRun(partial, run(-1.0f, 9.00f, 0.45f, 0.60f));
    CHECK(only200.recorded);
    CHECK(only200.newBest100to200);
    CHECK(!only200.newBest100);
    CHECK(partial.count == 1);
    CHECK(!partial.has100);

    clearRunLog(log);
    CHECK(log.count == 0);
    CHECK(!log.has100);
    CHECK(!log.has100to200);
    CHECK(!log.hasBrake);
    CHECK(log.best100.grip == 1.0f);  // back to the struct defaults

    // Brake stops: the shortest wins, and an implausible one is refused rather
    // than stored as a record.
    using drivingoverhaul::addBrakeRun;
    using drivingoverhaul::BrakeRecord;
    BrakeRecord stop;
    stop.distanceM = 41.5f;
    stop.seconds = 2.9f;
    stop.strength = 1.5f;
    stop.bias = 0.0f;
    CHECK(addBrakeRun(log, stop));
    CHECK(log.hasBrake);
    CHECK(log.bestBrake.distanceM == 41.5f);

    BrakeRecord worse = stop;
    worse.distanceM = 45.0f;
    CHECK(!addBrakeRun(log, worse));
    CHECK(log.bestBrake.distanceM == 41.5f);

    BrakeRecord shorter = stop;
    shorter.distanceM = 38.2f;
    shorter.strength = 2.0f;
    CHECK(addBrakeRun(log, shorter));
    CHECK(log.bestBrake.strength == 2.0f);

    BrakeRecord bogus = stop;
    bogus.distanceM = 0.5f;  // a misread speed, not a stop
    CHECK(!addBrakeRun(log, bogus));
    bogus.distanceM = 30.0f;
    bogus.seconds = 0.1f;
    CHECK(!addBrakeRun(log, bogus));
    CHECK(log.bestBrake.distanceM == 38.2f);

    return failures == 0 ? 0 : 1;
}
