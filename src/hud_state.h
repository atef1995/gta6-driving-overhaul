#pragma once

// Live plugin state the HUD component reads: telemetry published by the gearbox
// hook, the assist modes and cut flags set by the script fiber, the vehicle
// flags, and the style settings. Declared at global scope, matching the plugin's
// flat-globals convention; the definitions stay in src/plugin.cpp, which owns
// every write.

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "hud_layout.h"

// Vehicle and drive state.
extern std::atomic<int> g_mode;
extern std::atomic<bool> g_inVehicle;
extern std::atomic<bool> g_tcCutting;
extern std::atomic<bool> g_scCutting;
extern std::atomic<bool> g_handbrakeOn;
extern std::atomic<int> g_launchState;
extern std::atomic<int> g_tcMode;
extern std::atomic<int> g_scMode;

// Telemetry from the gearbox detour. Negative gear indices mean "not known yet".
extern std::atomic<int> g_telemetryGear;
extern std::atomic<int> g_telemetryFirst;
extern std::atomic<float> g_telemetryRpm;
extern std::atomic<float> g_telemetryThrottle;
extern std::atomic<float> g_telemetrySpeed;
// Negative fuel means the game gave no reading, and the needle is left off.
extern std::atomic<float> g_fuelLevel;
extern std::atomic<bool> g_indicatorLeft;
extern std::atomic<bool> g_indicatorRight;

// Style settings.
extern std::atomic<bool> g_showHud;
extern std::atomic<int> g_hudStyle;
extern std::atomic<float> g_twinScale;
// 0 auto, 1 km/h, 2 mph: what the styles print beside the speed.
extern std::atomic<int> g_speedUnit;
extern std::atomic<int> g_twinCorner;

// Artwork paths, relative to ViceHook's folder (where createTexture resolves).
extern char g_dialImagePath[260];
extern char g_clusterImagePath[260];
extern char g_tachoImagePath[260];
extern char g_amgImagePath[260];
extern char g_amg2ImagePath[260];

// Helpers the styles use, defined by the plugin shell.
float clampValue(float value, float low, float high);
bool useMetricSpeed();
void formatClock(char* out, std::size_t size);

// Texture id per artwork, created once per path; -1 when the file is missing.
int dialTexture();
int clusterTexture();
int tachoTexture();
int amgTexture();
int amg2Texture();
