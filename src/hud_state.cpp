#include "hud_state.h"

#include "assists.h"
#include "hud_draw.h"
#include "launch_control.h"
#include "natives.h"  // the clock and unit natives, drawText's siblings

#include <cstdio>

// Definitions of the state src/hud_state.h declares. The plugin shell owns every
// write; this file only gives the HUD component somewhere to link against, so a
// style can be drawn without including the plugin's internals.

// Relative to ViceHook's folder, which is where createTexture resolves paths.
char g_dialImagePath[260] = "dial_m5.png";
char g_clusterImagePath[260] = "dial_cluster.png";
// Single tacho, paired with dial_m5.png as the Twin style.
char g_tachoImagePath[260] = "dial_tacho.png";
// The AMG pair: a 330 km/h speedometer and a 0-8 tacho on one picture.
char g_amgImagePath[260] = "dial_amg.png";
// The AMG2 cluster: same two dials, plus a printed gear selector and a centre
// screen the TC/SC lamps go on.
char g_amg2ImagePath[260] = "dial_amg2.png";

std::atomic<int> g_mode{kModeNormal};
std::atomic<bool> g_inVehicle{false};
std::atomic<bool> g_tcCutting{false};
// Handbrake input, published for the AMG2 screen's parking-brake lamp.
std::atomic<bool> g_handbrakeOn{false};
std::atomic<bool> g_scCutting{false};
std::atomic<int> g_launchState{
    static_cast<int>(drivingoverhaul::LaunchState::Disabled)};

std::atomic<int> g_telemetryGear{0};
std::atomic<int> g_telemetryFirst{1};
std::atomic<float> g_telemetryRpm{0.0f};
std::atomic<float> g_telemetryThrottle{0.0f};
std::atomic<float> g_telemetrySpeed{0.0f};

// Negative means the game did not give us a reading, in which case the needle is
// left off rather than parked at a made-up value.
std::atomic<float> g_fuelLevel{-1.0f};
std::atomic<bool> g_indicatorLeft{false};
std::atomic<bool> g_indicatorRight{false};

std::atomic<bool> g_showHud{true};
// Default is the M5 twin pair; see hudStyleName() for the index map.
std::atomic<int> g_hudStyle{kStyleTwin};
// Size and corner of the picture-dial pairs (Twin). The artwork is a bitmap, so
// both have to be settings rather than constants for this screen.
std::atomic<float> g_twinScale{0.75f};
std::atomic<int> g_twinCorner{0};
std::atomic<int> g_speedUnit{0};  // 0 auto, 1 km/h, 2 mph

// The live placements: one per readout per style, written by the dev editor and
// read by every picture style.
Placement g_devOffset[kSlotCount][kHudStyleCount];

std::atomic<int> g_tcMode{static_cast<int>(drivingoverhaul::AssistMode::Normal)};
std::atomic<int> g_scMode{static_cast<int>(drivingoverhaul::AssistMode::Normal)};

float clampValue(float value, float low, float high) {
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

void formatClock(char* out, std::size_t size) {
    const int hours = CLOCK::GET_CLOCK_HOURS();
    const int minutes = CLOCK::GET_CLOCK_MINUTES();
    if (MISC::_SHOULD_USE_24_HOUR_CLOCK()) {
        std::snprintf(out, size, "%02d:%02d", hours, minutes);
        return;
    }
    int hour12 = hours % 12;
    if (hour12 == 0)
        hour12 = 12;
    std::snprintf(out, size, "%d:%02d %s", hour12, minutes,
                  hours >= 12 ? "PM" : "AM");
}

bool useMetricSpeed() {
    const int unit = g_speedUnit.load(std::memory_order_relaxed);
    if (unit == 1)
        return true;
    if (unit == 2)
        return false;
    return MISC::SHOULD_USE_METRIC_MEASUREMENTS() != 0;
}

int dialTexture() { return drivingoverhaul::cachedTexture(0, g_dialImagePath); }

int clusterTexture() { return drivingoverhaul::cachedTexture(1, g_clusterImagePath); }

int tachoTexture() { return drivingoverhaul::cachedTexture(2, g_tachoImagePath); }

int amgTexture() { return drivingoverhaul::cachedTexture(3, g_amgImagePath); }

int amg2Texture() { return drivingoverhaul::cachedTexture(4, g_amg2ImagePath); }
