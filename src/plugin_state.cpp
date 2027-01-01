#include "plugin_state.h"

#include "assists.h"
#include "pad_buttons.h"
#include "vicehook_exports.h"
#include "policy.h"
#include "hud_draw.h"
#include "launch_control.h"
#include "natives.h"  // the clock and unit natives, drawText's siblings

#include <cstdio>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

// Definitions of the state src/plugin_state.h declares. The plugin shell owns every
// write; this file only gives the HUD component somewhere to link against, so a
// style can be drawn without including the plugin's internals.

// The INI this install reads and writes, built from the module path in DllMain.
char g_iniPath[MAX_PATH] = {};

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
std::atomic<bool> g_engineDamaged{false};
std::atomic<bool> g_scCutting{false};
// Assist output the telemetry log records; written by the script fiber.
bool g_hoodCamActive = false;
float g_smoothedPowerScale = 1.0f;

std::atomic<int> g_launchState{
    static_cast<int>(drivingoverhaul::LaunchState::Disabled)};

std::atomic<int> g_telemetryGear{0};
std::atomic<int> g_telemetryFirst{1};
std::atomic<float> g_telemetryRpm{0.0f};
std::atomic<float> g_telemetryRpmAbs{0.0f};
std::atomic<float> g_telemetryThrottle{0.0f};
std::atomic<float> g_telemetrySpeed{0.0f};

// Negative means the game did not give us a reading, in which case the needle is
// left off rather than parked at a made-up value.
std::atomic<float> g_fuelLevel{-1.0f};
std::atomic<bool> g_indicatorLeft{false};
std::atomic<bool> g_indicatorRight{false};

std::atomic<bool> g_showHud{true};
// One-shot latch: the plugin shell shows the notification when it is set.
std::atomic<bool> g_hudNotify{false};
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

std::atomic<int> g_tcMode{
    static_cast<int>(drivingoverhaul::AssistMode::Normal)};
std::atomic<int> g_scMode{
    static_cast<int>(drivingoverhaul::AssistMode::Normal)};

using drivingoverhaul::viceHookExport;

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

int dialTexture() {
    return drivingoverhaul::cachedTexture(0, g_dialImagePath);
}

int clusterTexture() {
    return drivingoverhaul::cachedTexture(1, g_clusterImagePath);
}

int tachoTexture() {
    return drivingoverhaul::cachedTexture(2, g_tachoImagePath);
}

int amgTexture() {
    return drivingoverhaul::cachedTexture(3, g_amgImagePath);
}

int amg2Texture() {
    return drivingoverhaul::cachedTexture(4, g_amg2ImagePath);
}

int engineTexture() {
    return drivingoverhaul::cachedTexture(5, "engine_light.png");
}

int audiTexture() {
    return drivingoverhaul::cachedTexture(8, "dial_audi.png");
}

int engineOffTexture() {
    return drivingoverhaul::cachedTexture(6, "engine_light_off.png");
}

int handbrakeTexture() {
    return drivingoverhaul::cachedTexture(7, "handbrake_light.png");
}

std::atomic<float> g_minRpm{drivingoverhaul::kDefaultConfig.minRpm};

std::atomic<float> g_maxRpm{drivingoverhaul::kDefaultConfig.maxRpm};

std::atomic<float> g_throttleFloor{
    drivingoverhaul::kDefaultConfig.throttleFloor};

std::atomic<bool> g_holdFirstGear{
    drivingoverhaul::kDefaultConfig.holdFirstGear};


std::atomic<int> g_upshiftKey{VK_PRIOR};

std::atomic<int> g_downshiftKey{VK_NEXT};

std::atomic<int> g_bindingItem{-1};


std::atomic<int> g_manualGear{-1};

std::atomic<bool> g_manualRefused{false};

std::atomic<bool> g_notify{false};


std::atomic<float> g_rightTrigger{0.0f};

std::atomic<float> g_tcCutNormal{0.25f};

std::atomic<float> g_tcCutSport{0.60f};

std::atomic<float> g_scSlipNormal{5.0f};

std::atomic<float> g_scSlipSport{9.0f};

std::atomic<int> g_hoodCamKey{VK_F10};

std::atomic<int> g_hudKey{VK_F9};

std::atomic<bool> g_devMode{false};

std::atomic<bool> g_clusterProbe{false};

drivingoverhaul::CameraBook g_cameraBook;
std::atomic<int> g_seatCamKey{VK_F8};
std::atomic<int> g_interiorCamKey{VK_F5};
std::atomic<int> g_viewModeKey{VK_F6};
std::atomic<int> g_followCamKey{VK_F3};
std::atomic<int> g_followDistance{drivingoverhaul::kFollowNormal};
std::atomic<float> g_pluginMsAvg{0.0f};
std::atomic<float> g_pluginMsWorst{0.0f};
std::atomic<float> g_pluginMsHud{0.0f};
std::atomic<float> g_frameMsAvg{0.0f};
std::atomic<float> g_hoodOffsetForward{0.05f};

std::atomic<float> g_hoodOffsetSide{0.0f};

std::atomic<float> g_hoodOffsetUp{0.15f};

std::atomic<int> g_lampEditTarget{kEditTc};


std::atomic<bool> g_telemetryEnabled{false};

std::atomic<bool> g_launchEnabled{false};

std::atomic<float> g_launchRpm{0.60f};

std::atomic<float> g_launchGrip{0.45f};

std::atomic<float> g_tcSlipTrigger{0.05f};

std::atomic<bool> g_brakeBoost{true};

std::atomic<bool> g_timingLog{false};

std::atomic<float> g_brakeStrength{1.0f};
std::atomic<float> g_brakeBias{0.0f};
std::atomic<int> g_modeButton{drivingoverhaul::kPadButtonDefaultMode};

std::atomic<int> g_tcButton{drivingoverhaul::kPadButtonDefaultTc};

std::atomic<int> g_scButton{drivingoverhaul::kPadButtonDefaultSc};

std::atomic<int> g_upshiftPad{drivingoverhaul::kPadButtonDefaultShiftUp};

std::atomic<int> g_downshiftPad{drivingoverhaul::kPadButtonDefaultShiftDown};

std::atomic<bool> g_lockAssistButtons{false};

std::atomic<bool> g_menuOpen{false};

std::atomic<int> g_menuIndex{0};

std::atomic<int> g_menuPage{0};

std::atomic<int> g_menuScroll{0};

std::atomic<bool> g_configDirty{false};

std::atomic<bool> g_configLoaded{false};


std::atomic<unsigned> g_telemetryModel{0};


void cycleTcMode(int direction) {
    // Four states (Default, Normal, Sport, Off); left steps back instead of
    // stepping forward like right does.
    g_tcMode.store((g_tcMode.load() + (direction >= 0 ? 1 : 3)) % 4);
    g_configDirty.store(true);
}


void cycleScMode(int direction) {
    g_scMode.store((g_scMode.load() + (direction >= 0 ? 1 : 3)) % 4);
    g_configDirty.store(true);
}


void cycleMode(int direction) {
    // Three modes (Normal, Sport, Manual).
    const int next =
        (g_mode.load(std::memory_order_relaxed) + (direction >= 0 ? 1 : 2)) % 3;
    g_mode.store(next, std::memory_order_relaxed);
    g_manualGear.store(-1, std::memory_order_relaxed);
    g_manualRefused.store(false, std::memory_order_relaxed);
    g_configDirty.store(true, std::memory_order_relaxed);
    g_notify.store(true, std::memory_order_relaxed);
}


void toggleHud() {
    g_showHud.store(!g_showHud.load(std::memory_order_relaxed),
                    std::memory_order_relaxed);
    g_hudNotify.store(true, std::memory_order_relaxed);
    g_configDirty.store(true, std::memory_order_relaxed);
}


void toggleTelemetryLog() {
    const bool enabled = !g_telemetryEnabled.load(std::memory_order_relaxed);
    g_telemetryEnabled.store(enabled, std::memory_order_relaxed);
    if (!enabled)
        closeTelemetry();
    g_configDirty.store(true, std::memory_order_relaxed);
}


const char* hudStyleName(int style) {
    // Index 1 is retired (it was the drawn Circular dial). The slot stays empty
    // so the indices of the styles after it — and every dev_*_<style> key in an
    // existing INI — keep their meaning.
    static const char* const kNames[kHudStyleCount] = {
        "Bar",     nullptr,    "Gauge",       "M5 dial",   "BMW M5 cluster",
        "M5 twin", "AMG dial", "AMG cluster", "TT cluster"};
    return style >= 0 && style < kHudStyleCount ? kNames[style] : nullptr;
}


bool hudStyleExists(int style) {
    return hudStyleName(style) != nullptr;
}


int nextHudStyle(int current, int direction) {
    int style = current;
    for (int step = 0; step < kHudStyleCount; ++step) {
        style = (style + direction + kHudStyleCount) % kHudStyleCount;
        if (hudStyleExists(style))
            return style;
    }
    return current;
}


bool reservedActionKey(int key) {
    switch (key) {
    case VK_F11:
    case VK_F12:
    case VK_UP:
    case VK_DOWN:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_RETURN:
    case VK_TAB:
    case VK_ESCAPE:
    case VK_BACK:
    case VK_INSERT:
        return true;
    default:
        return false;
    }
}


const char* keyLabel(int key, char* buffer, std::size_t size) {
    switch (key) {
    case VK_PRIOR:
        return "Page Up";
    case VK_NEXT:
        return "Page Down";
    case VK_GAMEPAD_A:
        return "Pad A";
    case VK_GAMEPAD_B:
        return "Pad B";
    case VK_GAMEPAD_X:
        return "Pad X";
    case VK_GAMEPAD_Y:
        return "Pad Y";
    case VK_GAMEPAD_LEFT_SHOULDER:
        return "Pad LB";
    case VK_GAMEPAD_RIGHT_SHOULDER:
        return "Pad RB";
    case VK_GAMEPAD_DPAD_UP:
        return "Pad Up";
    case VK_GAMEPAD_DPAD_DOWN:
        return "Pad Down";
    case VK_GAMEPAD_DPAD_LEFT:
        return "Pad Left";
    case VK_GAMEPAD_DPAD_RIGHT:
        return "Pad Right";
    default:
        break;
    }

    const UINT scan = MapVirtualKeyA(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
    if (scan != 0) {
        char name[64] = {};
        if (GetKeyNameTextA(static_cast<LONG>(scan) << 16, name, sizeof(name)) >
            0)
            std::snprintf(buffer, size, "%s", name);
        else
            std::snprintf(buffer, size, "Key 0x%02X", key);
    } else {
        std::snprintf(buffer, size, "Key 0x%02X", key);
    }
    return buffer;
}


void notify(const char* text) {
    using NotifyFn = void (*)(const char*);
    static NotifyFn fn = viceHookExport<NotifyFn>("showNotification");
    if (fn != nullptr)
        fn(text);
    else
        logLine(text);
}

// Runtime state of the assist/launch/brake layer in the script fiber. Defined
// here so the modules that read it (telemetry, HUD) link without the shell.
std::atomic<float> g_coolantC{-1000.0f};  // Celsius
Entity g_launchOverrideVehicle{};

Entity g_launchGripVehicle{};

float g_launchGripStock = 0.0f;

bool g_launchGripApplied = false;

drivingoverhaul::RunLog g_runLog{};
// Locks the TC/SC pad shortcuts so a long drive cannot change them by accident.
// Off by default: the player asked for the shortcuts, so they work until they say
// otherwise. The menu rows keep working either way.
Entity g_brakeVehicle{};
bool g_brakeApplied = false;
bool g_brakeHandbrakePulsed = false;
Entity g_lastAssistVehicle{};
Entity g_powerCutVehicle{};
bool g_powerCutActive = false;
