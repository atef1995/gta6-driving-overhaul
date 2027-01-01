#pragma once

// Live plugin state the HUD component reads: telemetry published by the gearbox
// hook, the assist modes and cut flags set by the script fiber, the vehicle
// flags, and the style settings. Declared at global scope, matching the plugin's
// flat-globals convention; the definitions stay in src/plugin.cpp, which owns
// every write.

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "camera_profiles.h"
#include "hud_layout.h"
#include "run_log.h"
#include "types.h"  // Entity

// Vehicle and drive state.
extern std::atomic<int> g_mode;
extern std::atomic<bool> g_inVehicle;
extern std::atomic<bool> g_tcCutting;
extern std::atomic<bool> g_scCutting;
extern std::atomic<bool> g_handbrakeOn;
// Set when the engine has taken damage, for the check-engine light.
extern std::atomic<bool> g_engineDamaged;
extern std::atomic<int> g_launchState;
extern std::atomic<int> g_tcMode;
extern std::atomic<int> g_scMode;

// Telemetry from the gearbox detour. Negative gear indices mean "not known yet".
extern std::atomic<int> g_telemetryGear;
extern std::atomic<int> g_telemetryFirst;
extern std::atomic<float> g_telemetryRpm;
// Engine speed in RPM, not the share of redline: the TT-style tacho prints
// thousands and its arc stops where the redline is.
extern std::atomic<float> g_telemetryRpmAbs;
extern std::atomic<float> g_telemetryThrottle;
extern std::atomic<float> g_telemetrySpeed;
// Negative fuel means the game gave no reading, and the needle is left off.
extern std::atomic<float> g_fuelLevel;
extern std::atomic<bool> g_indicatorLeft;
extern std::atomic<bool> g_indicatorRight;

// Style settings.
extern std::atomic<bool> g_showHud;
// Set when the HUD visibility should be announced by the plugin shell.
extern std::atomic<bool> g_hudNotify;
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

// The check-engine icons: lit (engine_light.png) and unlit (engine_light_off.png),
// resolved once from beside ViceHook.dll.
int engineTexture();
int engineOffTexture();

// The handbrake lamp artwork, handbrake_light.png.
int handbrakeTexture();

// The TT-style cluster artwork, dial_audi.png.
int audiTexture();

// Path of the plugin INI, built from the module path at load.
extern char g_iniPath[260];

// Tunables: written by the settings table (src/settings.h) and edited by the menu.
extern std::atomic<float> g_minRpm;
extern std::atomic<float> g_maxRpm;
extern std::atomic<float> g_throttleFloor;
extern std::atomic<bool> g_holdFirstGear;
extern std::atomic<int> g_upshiftKey;
extern std::atomic<int> g_downshiftKey;
extern std::atomic<float> g_tcCutNormal;
extern std::atomic<float> g_tcCutSport;
extern std::atomic<float> g_scSlipNormal;
extern std::atomic<float> g_scSlipSport;
extern std::atomic<int> g_hoodCamKey;
// The seat view key; F8 by default, the first free function key.
extern std::atomic<int> g_seatCamKey;
// The interior view key (F5) and the game's own view mode key (F6).
extern std::atomic<int> g_interiorCamKey;
extern std::atomic<int> g_viewModeKey;
// The chase-camera key; F3 by default.
extern std::atomic<int> g_followCamKey;
// The chase view's distance step, kFollowClose..kFollowLong.
extern std::atomic<int> g_followDistance;
extern std::atomic<int> g_hudKey;
extern std::atomic<float> g_hoodOffsetForward;
extern std::atomic<float> g_hoodOffsetSide;
extern std::atomic<float> g_hoodOffsetUp;
// What this plugin's own code costs per frame, measured around the script tick
// and published every two seconds: the dev overlay prints it, so nothing has to
// be typed into the console while driving.
extern std::atomic<float> g_pluginMsAvg;
extern std::atomic<float> g_pluginMsWorst;
// The share of that which went on drawing the overlay, so "the HUD costs half of
// it" is measurable instead of argued.
extern std::atomic<float> g_pluginMsHud;
// The game's own frame time over the same two seconds, so the mod's cost can be
// turned into the frame rate it takes away.
extern std::atomic<float> g_frameMsAvg;
// Saved camera placements, one entry per vehicle model, kept in the ini as
// cam_hood_<model> and cam_seat_<model>. The global hood_offset_* settings are
// what a model nobody has tuned uses.
extern drivingoverhaul::CameraBook g_cameraBook;
extern std::atomic<bool> g_launchEnabled;
extern std::atomic<float> g_launchRpm;
extern std::atomic<float> g_launchGrip;
// How much wheel overspeed counts as spin for traction control. 12% was too
// eager at speed, where a few percent of slip is normal.
extern std::atomic<float> g_tcSlipTrigger;
// Whether strength above the grip limit is delivered by bleeding speed (on, the
// old feel) or leaves the car's own brakes alone (off, authentic).
extern std::atomic<bool> g_brakeBoost;
// Whether a finished launch or stop is reported on screen and in the log. Off
// by default: the mod should not talk during a drive unless asked.
extern std::atomic<bool> g_timingLog;
extern std::atomic<float> g_brakeStrength;
extern std::atomic<float> g_brakeBias;
extern std::atomic<int> g_modeButton;
extern std::atomic<int> g_tcButton;
extern std::atomic<int> g_scButton;
extern std::atomic<int> g_upshiftPad;
extern std::atomic<int> g_downshiftPad;
extern std::atomic<bool> g_lockAssistButtons;
extern std::atomic<bool> g_devMode;
extern std::atomic<bool> g_clusterProbe;
extern std::atomic<int> g_lampEditTarget;
extern std::atomic<bool> g_telemetryEnabled;
extern std::atomic<unsigned> g_telemetryModel;

// Assist output and camera state the telemetry log records.
extern bool g_hoodCamActive;
extern float g_smoothedPowerScale;

// Assist/launch/brake runtime state, owned by the script fiber.
extern std::atomic<float> g_coolantC;
extern Entity g_launchOverrideVehicle;
// Launch grip: the car whose low-speed traction loss was rewritten, the stock
// value to put back, and whether a write is outstanding.
extern Entity g_launchGripVehicle;
extern float g_launchGripStock;
extern bool g_launchGripApplied;
// The session's best launches, with the settings that produced them. Shown by
// the menu's Log tab; owned by the script fiber.
extern drivingoverhaul::RunLog g_runLog;
extern Entity g_brakeVehicle;
extern bool g_brakeApplied;
extern bool g_brakeHandbrakePulsed;
extern Entity g_lastAssistVehicle;
extern Entity g_powerCutVehicle;
extern bool g_powerCutActive;

// Driving and input state.
extern std::atomic<float> g_rightTrigger;
extern std::atomic<int> g_manualGear;
extern std::atomic<bool> g_manualRefused;
extern std::atomic<bool> g_notify;
extern std::atomic<int> g_bindingItem;

// Menu state and the config dirty/loaded flags.
extern std::atomic<bool> g_menuOpen;
extern std::atomic<int> g_menuIndex;
extern std::atomic<int> g_menuPage;
extern std::atomic<int> g_menuScroll;
extern std::atomic<bool> g_configDirty;
extern std::atomic<bool> g_configLoaded;

// Actions the menu rows and the pad hotkeys share, so the two paths cannot
// disagree about what a press does.
void cycleMode(int direction);
void cycleTcMode(int direction);
void cycleScMode(int direction);
void toggleHud();
void toggleTelemetryLog();

// Names for the values the menu prints.
const char* hudStyleName(int style);
bool hudStyleExists(int style);
int nextHudStyle(int current, int direction);
const char* keyLabel(int key, char* buffer, std::size_t size);
bool reservedActionKey(int key);

// Owned by the plugin shell, called from the menu.
void notify(const char* text);
void closeTelemetry();
