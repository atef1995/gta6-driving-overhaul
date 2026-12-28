#pragma once

#include <cmath>
#include <cstddef>
#include <cstdio>

namespace drivingoverhaul {

// One finished launch, with the settings that produced it. A best time on its
// own says nothing — it was set on some grip, some launch RPM, some drive mode
// and some traction mode, and the point of the log tab is to read the number
// and those values together.
struct RunRecord {
    float timeTo100Kph = -1.0f;
    float time100To200 = -1.0f;
    float distanceM = 0.0f;
    float grip = 1.0f;        // launch grip multiplier in force (1 = stock)
    float launchRpm = 0.60f;  // launch RPM target in force
    int driveMode = 0;        // kModeNormal / kModeSport / kModeManual
    int tcMode = 0;           // AssistMode as an int
    int scMode = 0;
};

// A stop from 100 km/h, with the brake settings that produced it. The start
// speed is kept because a stop from 143 km/h and a stop from 107 km/h cannot be
// compared by distance: decelMps2 is the speed-independent number, and the menu
// shows the equivalent distance from 100 km/h.
struct BrakeRecord {
    float distanceM = -1.0f;
    float seconds = -1.0f;
    float startKph = -1.0f;
    float decelMps2 = -1.0f;
    float strength = 1.0f;
    float bias = 0.0f;
};

// The best of each mark is kept separately: the quickest launch and the
// quickest rolling pull are usually different runs, and picking one "best run"
// would hide the other. `count` counts every run that produced at least one
// number, so a launch that was lifted before 60 km/h is not one.
struct RunLog {
    int count = 0;
    bool has100 = false;
    RunRecord best100;
    bool has100to200 = false;
    RunRecord best100to200;
    bool hasBrake = false;
    BrakeRecord bestBrake;
};

struct RunLogUpdate {
    bool recorded = false;
    bool newBest100 = false;
    bool newBest100to200 = false;
};

inline RunLogUpdate addRun(RunLog& log, const RunRecord& run) {
    RunLogUpdate update;
    if (!(run.timeTo100Kph >= 0.0f) && !(run.time100To200 >= 0.0f))
        return update;

    ++log.count;
    update.recorded = true;

    // Strictly better replaces; a tie keeps the earlier run, so the log does not
    // churn between two identical launches.
    if (run.timeTo100Kph >= 0.0f &&
        (!log.has100 || run.timeTo100Kph < log.best100.timeTo100Kph)) {
        log.best100 = run;
        log.has100 = true;
        update.newBest100 = true;
    }
    if (run.time100To200 >= 0.0f &&
        (!log.has100to200 ||
         run.time100To200 < log.best100to200.time100To200)) {
        log.best100to200 = run;
        log.has100to200 = true;
        update.newBest100to200 = true;
    }
    return update;
}

inline void clearRunLog(RunLog& log) {
    log = RunLog{};
}

// Shortest stop wins, judged on deceleration so two stops from different speeds
// can be compared at all. A stop that took less than a moment, or covered no
// ground, is a misread speed rather than a braking result.
inline float brakeDeceleration(const BrakeRecord& stop) {
    if (!(stop.distanceM > 1.0f) || !(stop.startKph > 1.0f))
        return -1.0f;
    const float v = stop.startKph / 3.6f;
    const float decel = (v * v) / (2.0f * stop.distanceM);
    return std::isfinite(decel) && decel > 0.0f ? decel : -1.0f;
}

// The same stop expressed as a distance from 100 km/h, which is the number a
// player can compare without doing arithmetic.
inline float brakeDistanceFrom100(const BrakeRecord& stop) {
    const float decel =
        stop.decelMps2 > 0.0f ? stop.decelMps2 : brakeDeceleration(stop);
    if (!(decel > 0.0f))
        return -1.0f;
    const float v = 100.0f / 3.6f;
    return (v * v) / (2.0f * decel);
}

inline bool addBrakeRun(RunLog& log, const BrakeRecord& stop) {
    if (!(stop.seconds >= 0.4f))
        return false;
    const float decel = brakeDeceleration(stop);
    if (decel <= 0.0f)
        return false;
    if (log.hasBrake && decel <= log.bestBrake.decelMps2)
        return false;
    log.bestBrake = stop;
    log.bestBrake.decelMps2 = decel;
    log.hasBrake = true;
    return true;
}

// "Stock" for a multiplier that writes nothing, else the number, so the menu and
// the log line cannot disagree about what 1.00 means.
inline const char* runGripLabel(float grip, char* buffer, std::size_t size) {
    if (grip >= 0.999f)
        return "Stock";
    if (buffer != nullptr && size > 0)
        std::snprintf(buffer, size, "%.2f", grip);
    return buffer != nullptr ? buffer : "Stock";
}

}  // namespace drivingoverhaul
