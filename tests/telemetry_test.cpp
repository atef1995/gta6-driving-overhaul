#include "telemetry.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

int main() {
    drivingoverhaul::TelemetrySample s{};
    s.timeMs = 1234;
    s.model = 0xAABBCCDD;
    s.speedMps = 10.0f;
    s.rpmShare = 0.75f;
    s.throttle = 0.5f;
    s.brake = 0.25f;
    s.steer = -0.1f;
    s.gear = 3;
    s.firstGear = 1;
    s.slipDegrees = 2.5f;
    s.wheelTraction = 0.9f;
    s.tcMode = 1;
    s.scMode = 2;
    s.powerScale = 1.0f;
    s.stabilityForce = 0.0f;
    s.hoodCamera = true;

    const std::string line = drivingoverhaul::telemetryLine(s);
    CHECK(line.find("1234,AABBCCDD,10.000,36.00") == 0);
    CHECK(line.find(",3,1,2.50,0.900,1,2,1.000,0.000,1") != std::string::npos);
    CHECK(std::string(drivingoverhaul::kTelemetryHeader).find("time_ms") == 0);
    return failures == 0 ? 0 : 1;
}
