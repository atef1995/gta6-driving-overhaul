#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace drivingoverhaul {

struct TelemetrySample {
    std::uint64_t timeMs;
    std::uint32_t model;
    float speedMps;
    float rpmShare;
    float throttle;
    float brake;
    float handbrake;
    float steer;
    int gear;
    int firstGear;
    float slipDegrees;
    float wheelTraction;
    int tcMode;
    int scMode;
    float powerScale;
    float stabilityCut;
    bool hoodCamera;
    int launchState;
    int wheelspin;  // 1 while the rpm/speed ratio says the tyres are spinning
};

inline constexpr const char* kTelemetryHeader =
    "time_ms,model,speed_mps,speed_kph,rpm_share,throttle,brake,handbrake,"
    "steer,"
    "gear,first_gear,slip_deg,wheel_traction,tc_mode,sc_mode,power_scale,"
    "stability_cut,hood_camera,launch_state,wheelspin\n";

inline std::string telemetryLine(const TelemetrySample& s) {
    char line[512];
    std::snprintf(line, sizeof(line),
                  "%llu,%08X,%.3f,%.2f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%.2f,%."
                  "3f,%d,%d,%.3f,%.3f,%d,%d,%d\n",
                  static_cast<unsigned long long>(s.timeMs), s.model,
                  s.speedMps, s.speedMps * 3.6f, s.rpmShare, s.throttle,
                  s.brake, s.handbrake, s.steer, s.gear, s.firstGear,
                  s.slipDegrees, s.wheelTraction, s.tcMode, s.scMode,
                  s.powerScale, s.stabilityCut, s.hoodCamera ? 1 : 0,
                  s.launchState, s.wheelspin);
    return line;
}

}  // namespace drivingoverhaul
