#include "telemetry_log.h"

#include "assists.h"
#include "plugin_state.h"
#include "telemetry.h"
#include "vehicle_probe.h"

#include <windows.h>  // GetTickCount64

#include <cstdint>
#include <fstream>
#include <string>

// The CSV lives beside the plugin INI. Its file handle is owned here, so a
// toggle from the menu and the per-frame write cannot get out of step.
namespace {

std::ofstream g_telemetryFile;
std::string g_telemetryPath;
std::uint64_t g_lastTelemetryWrite = 0;

}  // namespace

using drivingoverhaul::vehicleBrake;
using drivingoverhaul::vehicleHandbrake;
using drivingoverhaul::vehicleSteering;
using drivingoverhaul::wheelTraction;

void closeTelemetry() {
    if (g_telemetryFile.is_open()) {
        g_telemetryFile.flush();
        g_telemetryFile.close();
    }
    g_lastTelemetryWrite = 0;
}

void openTelemetry() {
    if (!g_telemetryEnabled.load(std::memory_order_relaxed) ||
        g_telemetryPath.empty() || g_telemetryFile.is_open())
        return;
    g_telemetryFile.open(g_telemetryPath, std::ios::app);
    if (!g_telemetryFile)
        return;
    g_telemetryFile.seekp(0, std::ios::end);
    if (g_telemetryFile.tellp() == 0) {
        g_telemetryFile << drivingoverhaul::kTelemetryHeader;
        return;
    }

    // A log written by an older build has the wrong columns. Start a new one
    // instead of appending rows that its header does not describe.
    g_telemetryFile.flush();
    std::string firstLine;
    {
        std::ifstream reader(g_telemetryPath);
        std::getline(reader, firstLine);
    }
    // Compare the whole line, not a prefix: an older build's header is a prefix
    // of this one, and a prefix test happily accepts it.
    std::string expected(drivingoverhaul::kTelemetryHeader);
    while (!expected.empty() &&
           (expected.back() == '\n' || expected.back() == '\r'))
        expected.pop_back();
    while (!firstLine.empty() && (firstLine.back() == '\r'))
        firstLine.pop_back();
    if (!firstLine.empty() && expected == firstLine)
        return;

    g_telemetryFile.close();
    g_telemetryFile.open(g_telemetryPath, std::ios::trunc);
    if (g_telemetryFile)
        g_telemetryFile << drivingoverhaul::kTelemetryHeader;
}

void writeTelemetry(Entity vehicle, float speed, float slip,
                    const drivingoverhaul::AssistOutput& assist,
                    std::uint32_t model, int gear, int firstGear, int tc,
                    int sc, bool wheelspin) {
    if (!g_telemetryEnabled.load(std::memory_order_relaxed)) {
        closeTelemetry();
        return;
    }
    openTelemetry();
    if (!g_telemetryFile.is_open())
        return;

    const std::uint64_t now = GetTickCount64();
    if (g_lastTelemetryWrite != 0 && now - g_lastTelemetryWrite < 100)
        return;
    g_lastTelemetryWrite = now;

    drivingoverhaul::TelemetrySample sample{};
    sample.timeMs = now;
    sample.model = model;
    sample.speedMps = speed;
    sample.rpmShare = g_telemetryRpm.load(std::memory_order_relaxed);
    sample.throttle = g_rightTrigger.load(std::memory_order_relaxed);
    sample.brake = vehicleBrake(vehicle);
    sample.handbrake = vehicleHandbrake(vehicle);
    sample.steer = vehicleSteering(vehicle);
    sample.gear = gear;
    sample.firstGear = firstGear;
    sample.slipDegrees = slip;
    sample.wheelTraction = wheelTraction(vehicle);
    sample.tcMode = tc;
    sample.scMode = sc;
    sample.powerScale = g_smoothedPowerScale;
    sample.stabilityCut = assist.stabilityCut;
    sample.hoodCamera = g_hoodCamActive;
    sample.launchState = g_launchState.load(std::memory_order_relaxed);
    sample.wheelspin = wheelspin ? 1 : 0;
    sample.launchGrip = g_launchGrip.load(std::memory_order_relaxed);
    g_telemetryFile << drivingoverhaul::telemetryLine(sample);
    g_telemetryFile.flush();
}

// What Enter does on a row. The keyboard handler and the pad's RB+A both land
// here, so the two input paths cannot disagree about what a row means.
// The player's gearbox is the one whose update throttle follows the pad's RT.
// This is the same signal Manual-6 uses; it is distinctive at part throttle.


void setTelemetryPath(const char* path) {
    g_telemetryPath = path;
}
