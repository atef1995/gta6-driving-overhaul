#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "MinHook.h"
#include "policy.h"
#include "assists.h"
#include "hood_camera.h"
#include "update.h"
#include "telemetry.h"
#include "launch_control.h"
#include "brakes.h"
#include "pad_buttons.h"
#include "slip_ratio.h"
#include "menu_help.h"
#include "hud_dial.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace {

// Resolved by name later on: a loader without showNotification must not stop
// the plugin from importing at all (Windows error 127).
void notify(const char* text);

constexpr uintptr_t kGearboxUpdateRva = 0x5199c60;
constexpr uint32_t kGameTimestamp = 1794606036u;

constexpr int kEngagedOffset = 0xc4;
constexpr int kWantedOffset = 0xcc;
constexpr int kHighestOffset = 0xd8;
constexpr int kFirstOffset = 0xe8;

constexpr uint32_t kNeeded = 20;
constexpr int kMaxCandidates = 256;

constexpr int kModeNormal = 0;
constexpr int kModeSport = 1;
constexpr int kModeManual = 2;

constexpr int kGearsOffset = 0xd4;
constexpr int kLowestOffset = 0xdc;
constexpr int kReverseOffset = 0xe4;
constexpr int kRatiosOffset = 0x28;

using GearboxUpdate = void (*)(void*, float, float, float, float,
                               uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t);

GearboxUpdate g_original = nullptr;
void* g_target = nullptr;
bool g_hookEnabled = false;
bool g_installFailed = false;

std::atomic<int> g_mode{kModeNormal};
std::atomic<float> g_rightTrigger{0.0f};
std::atomic<bool> g_inVehicle{false};
std::atomic<bool> g_notify{false};

std::atomic<int> g_manualGear{-1};
std::atomic<bool> g_manualRefused{false};
std::atomic<int> g_upshiftKey{VK_PRIOR};
std::atomic<int> g_downshiftKey{VK_NEXT};
std::atomic<int> g_bindingItem{-1};

std::atomic<float> g_minRpm{drivingoverhaul::kDefaultConfig.minRpm};
std::atomic<float> g_maxRpm{drivingoverhaul::kDefaultConfig.maxRpm};
std::atomic<float> g_throttleFloor{drivingoverhaul::kDefaultConfig.throttleFloor};
std::atomic<bool> g_holdFirstGear{drivingoverhaul::kDefaultConfig.holdFirstGear};

// Set every frame by the assist block, read by the HUD: true while traction
// control is cutting power / stability control is trimming it.
std::atomic<bool> g_tcCutting{false};
// Handbrake input, published for the AMG2 screen's parking-brake lamp.
std::atomic<bool> g_handbrakeOn{false};
std::atomic<bool> g_scCutting{false};

// Learned per-gear grip ratios for the rpm/speed wheelspin detector.
drivingoverhaul::SlipRatioState g_slipState{};

std::atomic<bool> g_menuOpen{false};
std::atomic<int> g_menuIndex{0};
std::atomic<int> g_menuPage{0};
std::atomic<int> g_menuScroll{0};
std::atomic<bool> g_configDirty{false};
std::atomic<bool> g_configLoaded{false};

std::atomic<int> g_telemetryGear{0};
std::atomic<int> g_telemetryFirst{1};
std::atomic<float> g_telemetryRpm{0.0f};
std::atomic<float> g_telemetryThrottle{0.0f};
std::atomic<float> g_telemetrySpeed{0.0f};

std::atomic<bool> g_showHud{true};
std::atomic<bool> g_hudNotify{false};

std::atomic<bool> g_hoodCamRequest{false};
std::atomic<int> g_hoodCamKey{VK_F10};
std::atomic<int> g_hudKey{VK_F9};
bool g_hoodCamActive = false;
int g_hoodCam = -1;
Entity g_hoodCamVehicle{};

std::atomic<bool> g_devMode{false};
// Logs every candidate fuel/coolant/indicator field name once a second, so one
// drive shows which of them this build actually answers.
std::atomic<bool> g_clusterProbe{false};
std::atomic<float> g_hoodOffsetForward{0.05f};
std::atomic<float> g_hoodOffsetSide{0.0f};
std::atomic<float> g_hoodOffsetUp{0.15f};
std::atomic<unsigned> g_telemetryModel{0};

std::atomic<bool> g_updateStarted{false};
std::atomic<bool> g_updateNotified{false};

std::atomic<bool> g_telemetryEnabled{false};
std::ofstream g_telemetryFile;
std::string g_telemetryPath;
std::uint64_t g_lastTelemetryWrite = 0;

std::atomic<int> g_tcMode{static_cast<int>(drivingoverhaul::AssistMode::Normal)};
std::atomic<int> g_scMode{static_cast<int>(drivingoverhaul::AssistMode::Normal)};
std::atomic<float> g_tcCutNormal{0.25f};
std::atomic<float> g_tcCutSport{0.60f};
std::atomic<float> g_scSlipNormal{5.0f};
std::atomic<float> g_scSlipSport{9.0f};
// Default is the M5 twin pair; see hudStyleName() for the index map.
std::atomic<int> g_hudStyle{5};
// Size and corner of the picture-dial pairs (Twin). The artwork is a bitmap, so
// both have to be settings rather than constants for this screen.
std::atomic<float> g_twinScale{0.75f};
std::atomic<int> g_twinCorner{0};  // 0 bottom right, 1 bottom left, 2 top right, 3 top left
// Bar, (retired), Gauge, Image, Cluster, Twin, AMG, AMG2.
constexpr int kHudStyleCount = 8;
// Styles that place a TC/SC warning light on their own artwork.
constexpr int kStyleImage = 3;
constexpr int kStyleCluster = 4;
constexpr int kStyleTwin = 5;
constexpr int kStyleAmg = 6;
constexpr int kStyleAmg2 = 7;

// Where the TC/SC warning lights sit on the picture styles, as window fractions
// added to each style's own anchor. One pair per style so a lamp moved on the
// cluster stays put on the Twin; the dev-mode editor writes them and they save
// as lamp_tc_x_<style> and friends.
struct Placement {
    float x = 0.0f;     // window-fraction offset from the style's own anchor
    float y = 0.0f;
    // Multiplier on the designed size: text height, or needle length on the
    // needle slots.
    float size = 1.0f;
    // Degrees clockwise, for the arcs only (the fuel bar): rotates its span so
    // it can be matched to a printed scale whose centre is off.
    float rot = 0.0f;
};
// One editable placement per readout per style. Dev mode moves and resizes the
// selected one, and the values persist as dev_<slot>_<axis>_<style> keys.
constexpr int kSlotTc = 0;
constexpr int kSlotSc = 1;
constexpr int kSlotGear = 2;
constexpr int kSlotClock = 3;
constexpr int kSlotSpeed = 4;
constexpr int kSlotBrake = 5;
// One per needle, in draw order: speed first, then the tacho, then any small
// gauge (the Cluster's fuel needle).
constexpr int kSlotNeedle1 = 6;
constexpr int kSlotNeedle2 = 7;
constexpr int kSlotNeedle3 = 8;
// The printed fuel bar on the AMG speedo (x/y move its centre, size its radius).
constexpr int kSlotFuel = 9;
constexpr int kSlotCount = 10;
Placement g_devOffset[kSlotCount][kHudStyleCount];

// Tuned in game and baked in, so a release ships the layout that was actually
// dialled in rather than the first guess. `Reset defaults` restores these too.
struct DevPlacementDefault {
    int slot;
    int style;
    Placement value;
};
constexpr DevPlacementDefault kDevPlacementDefaults[] = {
    {kSlotTc, kStyleCluster, {-0.022f, 0.004f, 1.00f}},
    {kSlotSc, kStyleCluster, {-0.032f, 0.004f, 1.00f}},
    {kSlotClock, kStyleCluster, {0.054f, -0.002f, 1.00f}},
    {kSlotNeedle3, kStyleCluster, {0.000f, 0.024f, 1.00f}},
    {kSlotTc, kStyleTwin, {-0.002f, 0.000f, 1.02f}},
    {kSlotSc, kStyleTwin, {-0.004f, 0.000f, 1.02f}},
    {kSlotClock, kStyleTwin, {0.000f, 0.002f, 0.96f}},
    {kSlotTc, kStyleImage, {0.006f, 0.000f, 1.06f}},
    {kSlotSc, kStyleImage, {-0.006f, 0.010f, 1.02f}},
    {kSlotFuel, kStyleAmg, {-0.002f, 0.012f, 1.00f}},
    {kSlotFuel, kStyleAmg2, {-0.002f, 0.014f, 1.00f, 5.5f}},
    {kSlotNeedle1, kStyleAmg2, {0.000f, 0.004f, 1.00f}},
    {kSlotTc, kStyleAmg2, {-0.008f, -0.008f, 1.00f}},
    {kSlotSc, kStyleAmg2, {-0.008f, -0.008f, 1.00f}},
    {kSlotClock, kStyleAmg2, {0.018f, -0.024f, 1.14f}},
    {kSlotSpeed, kStyleAmg2, {0.000f, 0.016f, 1.06f}},
    {kSlotBrake, kStyleAmg2, {0.000f, 0.004f, 1.00f}},
};

Placement devPlacementDefault(int slot, int style) {
    for (const DevPlacementDefault& entry : kDevPlacementDefaults) {
        if (entry.slot == slot && entry.style == style)
            return entry.value;
    }
    return Placement{};
}

// Restores every placement to its designed value. Called before the INI is
// read, so a saved file still wins, and by Reset defaults.
void applyDevPlacementDefaults() {
    for (int slot = 0; slot < kSlotCount; ++slot) {
        for (int style = 0; style < kHudStyleCount; ++style)
            g_devOffset[slot][style] = devPlacementDefault(slot, style);
    }
}
// Which readout the dev-mode editor moves.
constexpr int kEditTc = 0;
constexpr int kEditSc = 1;
constexpr int kEditGear = 2;
constexpr int kEditClock = 3;
constexpr int kEditSpeed = 4;
constexpr int kEditBrake = 5;
constexpr int kEditNeedle1 = 6;
constexpr int kEditNeedle2 = 7;
constexpr int kEditNeedle3 = 8;
constexpr int kEditFuel = 9;
constexpr int kEditCount = 10;
std::atomic<int> g_lampEditTarget{kEditTc};

const char* devSlotName(int slot) {
    static const char* const kNames[kSlotCount] = {
        "tc",   "sc",      "gear",   "clock",    "speed",
        "p",    "needle1", "needle2", "needle3", "fuel"};
    return slot >= 0 && slot < kSlotCount ? kNames[slot] : "tc";
}

int devSlotFromName(const std::string& name) {
    for (int slot = 0; slot < kSlotCount; ++slot) {
        if (name == devSlotName(slot))
            return slot;
    }
    return -1;
}

const char* devEditName(int target) {
    switch (target) {
    case kEditSc:
        return "SC";
    case kEditGear:
        return "gear";
    case kEditClock:
        return "clock";
    case kEditSpeed:
        return "speed";
    case kEditBrake:
        return "P";
    case kEditNeedle1:
        return "needle 1";
    case kEditNeedle2:
        return "needle 2";
    case kEditNeedle3:
        return "needle 3";
    case kEditFuel:
        return "fuel bar";
    default:
        return "TC";
    }
}

// How many needles the style actually draws; the editor only offers those.
int needleCountForStyle(int style) {
    switch (style) {
    case kStyleImage:
        return 1;
    case kStyleCluster:
        return 3;
    case kStyleTwin:
    case kStyleAmg:
    case kStyleAmg2:
        return 2;
    default:
        return 0;
    }
}

// Only the picture styles draw these lamps; Bar and Gauge lay their
// chips out against their own panel.
bool styleDrawsAssistLamps(int style) {
    return style == kStyleImage || style == kStyleCluster ||
           style == kStyleTwin || style == kStyleAmg2;
}

// The slot the editor would move, or nullptr when this style has no such
// readout, which is also how the editor decides what T can select.
Placement* devEditSlot(int style, int target) {
    switch (target) {
    case kEditGear:
        if (style == kStyleAmg || style == kStyleAmg2)
            return &g_devOffset[kSlotGear][style];
        return nullptr;
    case kEditClock:
        if (style == kStyleAmg2 || style == kStyleCluster ||
            style == kStyleTwin)
            return &g_devOffset[kSlotClock][style];
        return nullptr;
    case kEditSpeed:
        return style == kStyleAmg2 ? &g_devOffset[kSlotSpeed][style] : nullptr;
    case kEditBrake:
        return style == kStyleAmg2 ? &g_devOffset[kSlotBrake][style] : nullptr;
    case kEditFuel:
        if (style == kStyleAmg || style == kStyleAmg2)
            return &g_devOffset[kSlotFuel][style];
        return nullptr;
    case kEditNeedle1:
    case kEditNeedle2:
    case kEditNeedle3: {
        const int index = target - kEditNeedle1;
        if (index >= needleCountForStyle(style))
            return nullptr;
        return &g_devOffset[kSlotNeedle1 + index][style];
    }
    default:
        break;
    }
    if (!styleDrawsAssistLamps(style))
        return nullptr;
    return &g_devOffset[target == kEditSc ? kSlotSc : kSlotTc][style];
}

const Placement& lampOffsetFor(const char* name, int style) {
    return g_devOffset[name[0] == 'S' ? kSlotSc : kSlotTc][style];
}

// One name per style index; the draw dispatch and this list are the only two
// places a style has to be added.
// The game's own clock, formatted the way the HUD's locale asks for. Shared by
// every style that prints a clock so they cannot disagree.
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

const char* hudStyleName(int style) {
    // Index 1 is retired (it was the drawn Circular dial). The slot stays empty
    // so the indices of the styles after it — and every dev_*_<style> key in an
    // existing INI — keep their meaning.
    static const char* const kNames[kHudStyleCount] = {
        "Bar",   nullptr,       "Gauge",       "M5 dial",
        "BMW M5 cluster", "M5 twin", "AMG dial", "AMG cluster"};
    return style >= 0 && style < kHudStyleCount ? kNames[style] : nullptr;
}

bool hudStyleExists(int style) {
    return hudStyleName(style) != nullptr;
}

// Steps to the next (or previous) style that still exists, so a retired index
// can never be selected from the menu.
int nextHudStyle(int current, int direction) {
    int style = current;
    for (int step = 0; step < kHudStyleCount; ++step) {
        style = (style + direction + kHudStyleCount) % kHudStyleCount;
        if (hudStyleExists(style))
            return style;
    }
    return current;
}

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
// Fuel and coolant: negative means the game did not give us a reading, in which
// case the needle is left off rather than parked at a made-up value.
std::atomic<float> g_fuelLevel{-1.0f};    // 0..1
std::atomic<float> g_coolantC{-1000.0f};  // Celsius
std::atomic<bool> g_indicatorLeft{false};
std::atomic<bool> g_indicatorRight{false};
std::atomic<int> g_speedUnit{0}; // 0 auto, 1 km/h, 2 mph
std::atomic<bool> g_launchEnabled{false};
std::atomic<float> g_launchRpm{0.60f};
std::atomic<int> g_launchState{
    static_cast<int>(drivingoverhaul::LaunchState::Disabled)};
Entity g_launchOverrideVehicle{};
std::atomic<int> g_modeButton{drivingoverhaul::kPadButtonDefaultMode};
// Locks the TC/SC pad shortcuts so a long drive cannot change them by accident.
// Off by default: the player asked for the shortcuts, so they work until they say
// otherwise. The menu rows keep working either way.
std::atomic<bool> g_lockAssistButtons{false};
std::atomic<int> g_tcButton{drivingoverhaul::kPadButtonDefaultTc};
std::atomic<int> g_scButton{drivingoverhaul::kPadButtonDefaultSc};
std::atomic<int> g_upshiftPad{drivingoverhaul::kPadButtonDefaultShiftUp};
std::atomic<int> g_downshiftPad{drivingoverhaul::kPadButtonDefaultShiftDown};
std::atomic<float> g_brakeStrength{1.0f};  // 1.0 = stock
std::atomic<float> g_brakeBias{0.0f};      // 0 = stock, -1 rear, +1 front
Entity g_brakeVehicle{};
bool g_brakeApplied = false;
bool g_brakeHandbrakePulsed = false;
Entity g_lastAssistVehicle{};
Entity g_powerCutVehicle{};
bool g_powerCutActive = false;
float g_smoothedPowerScale = 1.0f;

char g_iniPath[MAX_PATH] = {};

struct Candidate {
    void* gearbox;
    uint32_t score;
    uint64_t seen;
};

Candidate g_candidates[kMaxCandidates];
int g_candidateCount = 0;
void* g_playerGearbox = nullptr;
void* g_manualGearbox = nullptr;
uint64_t g_lastHoldLog = 0;

template <typename T>
T loadValue(const void* base, int offset) {
    T value;
    std::memcpy(&value,
                static_cast<const unsigned char*>(base) + offset,
                sizeof(T));
    return value;
}

template <typename T>
void storeValue(void* base, int offset, T value) {
    std::memcpy(static_cast<unsigned char*>(base) + offset,
                &value,
                sizeof(T));
}

float clampValue(float value, float low, float high) {
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

float readFloat(const std::string& text, float fallback) {
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    return end != text.c_str() ? value : fallback;
}

bool readBool(const std::string& text, bool fallback) {
    return text == "1" || text == "true" || text == "yes" || text == "on"
               ? true
               : (text == "0" || text == "false" || text == "no" || text == "off"
                      ? false
                      : fallback);
}

int readInt(const std::string& text, int fallback) {
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    return end != text.c_str() && value > 0 && value < 256
               ? static_cast<int>(value)
               : fallback;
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
        if (GetKeyNameTextA(static_cast<LONG>(scan) << 16, name, sizeof(name)) > 0)
            std::snprintf(buffer, size, "%s", name);
        else
            std::snprintf(buffer, size, "Key 0x%02X", key);
    } else {
        std::snprintf(buffer, size, "Key 0x%02X", key);
    }
    return buffer;
}

void resetConfig() {
    g_mode.store(kModeNormal);
    g_minRpm.store(drivingoverhaul::kDefaultConfig.minRpm);
    g_maxRpm.store(drivingoverhaul::kDefaultConfig.maxRpm);
    g_throttleFloor.store(drivingoverhaul::kDefaultConfig.throttleFloor);
    g_holdFirstGear.store(drivingoverhaul::kDefaultConfig.holdFirstGear);
    g_upshiftKey.store(VK_PRIOR);
    g_downshiftKey.store(VK_NEXT);
    g_showHud.store(true);
    g_tcMode.store(static_cast<int>(drivingoverhaul::AssistMode::Normal));
    g_scMode.store(static_cast<int>(drivingoverhaul::AssistMode::Normal));
    g_tcCutNormal.store(0.25f);
    g_tcCutSport.store(0.60f);
    g_scSlipNormal.store(5.0f);
    g_scSlipSport.store(9.0f);
    g_hudStyle.store(kStyleTwin);
    std::snprintf(g_dialImagePath, sizeof(g_dialImagePath), "dial_m5.png");
    std::snprintf(g_clusterImagePath, sizeof(g_clusterImagePath),
                  "dial_cluster.png");
    std::snprintf(g_tachoImagePath, sizeof(g_tachoImagePath), "dial_tacho.png");
    std::snprintf(g_amgImagePath, sizeof(g_amgImagePath), "dial_amg.png");
    std::snprintf(g_amg2ImagePath, sizeof(g_amg2ImagePath), "dial_amg2.png");
    g_speedUnit.store(0);
    g_twinScale.store(0.75f);
    g_twinCorner.store(0);
    g_hoodCamKey.store(VK_F10);
    g_hudKey.store(VK_F9);
    g_devMode.store(false);
    g_clusterProbe.store(false);
    g_hoodOffsetForward.store(0.05f);
    g_hoodOffsetSide.store(0.0f);
    g_hoodOffsetUp.store(0.15f);
    g_lampEditTarget.store(0);
    applyDevPlacementDefaults();
    g_telemetryEnabled.store(false);
    g_launchEnabled.store(false);
    g_launchRpm.store(0.60f);
    g_brakeStrength.store(1.0f);
    g_brakeBias.store(0.0f);
    g_modeButton.store(drivingoverhaul::kPadButtonDefaultMode);
    g_lockAssistButtons.store(false);
    g_tcButton.store(drivingoverhaul::kPadButtonDefaultTc);
    g_scButton.store(drivingoverhaul::kPadButtonDefaultSc);
    g_upshiftPad.store(drivingoverhaul::kPadButtonDefaultShiftUp);
    g_downshiftPad.store(drivingoverhaul::kPadButtonDefaultShiftDown);
    g_configDirty.store(true);
}

// Keep the five pad bindings distinct: one press must never fire two actions.
// They resolve in priority order (mode, TC, SC, then the two shifts), so the
// bindings a player already had keep their buttons and the newcomer moves.
// Called both after loading the INI and after any menu edit that could create
// a duplicate.
bool resolvePadBindings(int bindings[5]) {
    if (drivingoverhaul::resolvePadButtonConflicts(bindings, 5) == 0)
        return false;
    char message[192];
    std::snprintf(message, sizeof(message),
                  "Driving Overhaul: pad buttons resolved to mode %s, shift %s/%s",
                  drivingoverhaul::padButtonName(bindings[0]),
                  drivingoverhaul::padButtonName(bindings[3]),
                  drivingoverhaul::padButtonName(bindings[4]));
    logLine(message);
    notify(message);
    return true;
}

void resolvePadBindingAtomics() {
    int bindings[5] = {g_modeButton.load(std::memory_order_relaxed),
                       g_tcButton.load(std::memory_order_relaxed),
                       g_scButton.load(std::memory_order_relaxed),
                       g_upshiftPad.load(std::memory_order_relaxed),
                       g_downshiftPad.load(std::memory_order_relaxed)};
    if (!resolvePadBindings(bindings))
        return;
    g_modeButton.store(bindings[0], std::memory_order_relaxed);
    g_tcButton.store(bindings[1], std::memory_order_relaxed);
    g_scButton.store(bindings[2], std::memory_order_relaxed);
    g_upshiftPad.store(bindings[3], std::memory_order_relaxed);
    g_downshiftPad.store(bindings[4], std::memory_order_relaxed);
    g_configDirty.store(true, std::memory_order_relaxed);
}

void loadConfig() {
    applyDevPlacementDefaults();
    if (g_iniPath[0] == '\0')
        return;

    std::ifstream file(g_iniPath);
    if (!file)
        return;

    float minRpm = drivingoverhaul::kDefaultConfig.minRpm;
    float maxRpm = drivingoverhaul::kDefaultConfig.maxRpm;
    float throttleFloor = drivingoverhaul::kDefaultConfig.throttleFloor;
    bool holdFirst = drivingoverhaul::kDefaultConfig.holdFirstGear;
    int driveMode = kModeNormal;
    int upshiftKey = VK_PRIOR;
    int downshiftKey = VK_NEXT;
    bool showHud = true;
    int tcMode = static_cast<int>(drivingoverhaul::AssistMode::Normal);
    int scMode = static_cast<int>(drivingoverhaul::AssistMode::Normal);
    float tcCutNormal = 0.25f;
    float tcCutSport = 0.60f;
    float scSlipNormal = 5.0f;
    float scSlipSport = 9.0f;
    int hudStyle = kStyleTwin;
    int speedUnit = 0;
    float twinScale = 0.75f;
    int twinCorner = 0;
    bool lockAssistButtons = false;
    std::string dialImage(g_dialImagePath);
    std::string clusterImage(g_clusterImagePath);
    std::string tachoImage(g_tachoImagePath);
    std::string amgImage(g_amgImagePath);
    std::string amg2Image(g_amg2ImagePath);
    int hoodCamKey = VK_F10;
    int hudKey = VK_F9;
    bool devMode = false;
    bool clusterProbe = false;
    float hoodOffsetForward = 0.05f;
    float hoodOffsetSide = 0.0f;
    float hoodOffsetUp = 0.15f;
    bool telemetryLog = false;
    bool launchControl = false;
    float launchRpm = 0.60f;
    float brakeStrength = 1.0f;
    float brakeBias = 0.0f;
    int modeButton = drivingoverhaul::kPadButtonDefaultMode;
    int tcButton = drivingoverhaul::kPadButtonDefaultTc;
    int scButton = drivingoverhaul::kPadButtonDefaultSc;
    int upshiftPad = drivingoverhaul::kPadButtonDefaultShiftUp;
    int downshiftPad = drivingoverhaul::kPadButtonDefaultShiftDown;

    std::string line;
    while (std::getline(file, line)) {
        const std::string::size_type equals = line.find('=');
        if (equals == std::string::npos)
            continue;

        const std::string key = line.substr(0, equals);
        const std::string value = line.substr(equals + 1);

        if (key == "min_rpm")
            minRpm = readFloat(value, minRpm);
        else if (key == "max_rpm")
            maxRpm = readFloat(value, maxRpm);
        else if (key == "throttle_floor")
            throttleFloor = readFloat(value, throttleFloor);
        else if (key == "hold_first_gear")
            holdFirst = readBool(value, holdFirst);
        else if (key == "drive_mode")
            driveMode = readInt(value, driveMode);
        else if (key == "upshift_key")
            upshiftKey = readInt(value, upshiftKey);
        else if (key == "downshift_key")
            downshiftKey = readInt(value, downshiftKey);
        else if (key == "show_hud")
            showHud = readBool(value, showHud);
        else if (key == "tc_mode")
            tcMode = readInt(value, tcMode);
        else if (key == "sc_mode")
            scMode = readInt(value, scMode);
        else if (key == "tc_cut_normal")
            tcCutNormal = readFloat(value, tcCutNormal);
        else if (key == "tc_cut_sport")
            tcCutSport = readFloat(value, tcCutSport);
        else if (key == "sc_slip_normal")
            scSlipNormal = readFloat(value, scSlipNormal);
        else if (key == "sc_slip_sport")
            scSlipSport = readFloat(value, scSlipSport);
        else if (key == "hud_style")
            hudStyle = readInt(value, hudStyle);
        else if (key == "dial_image") {
            if (!value.empty())
                dialImage = value;
        }
        else if (key == "speed_unit")
            speedUnit = readInt(value, speedUnit);
        else if (key == "twin_scale")
            twinScale = readFloat(value, twinScale);
        else if (key == "twin_corner")
            twinCorner = readInt(value, twinCorner);
        else if (key == "lock_assist_buttons")
            lockAssistButtons = readBool(value, lockAssistButtons);
        else if (key == "cluster_image") {
            if (!value.empty())
                clusterImage = value;
        }
        else if (key == "tacho_image") {
            if (!value.empty())
                tachoImage = value;
        }
        else if (key == "amg_image") {
            if (!value.empty())
                amgImage = value;
        }
        else if (key == "amg2_image") {
            if (!value.empty())
                amg2Image = value;
        }
        else if (key == "hood_cam_key")
            hoodCamKey = readInt(value, hoodCamKey);
        else if (key == "hud_key")
            hudKey = readInt(value, hudKey);
        else if (key == "dev_mode")
            devMode = readBool(value, devMode);
        else if (key == "cluster_probe")
            clusterProbe = readBool(value, clusterProbe);
        else if (key == "hood_offset_forward")
            hoodOffsetForward = readFloat(value, hoodOffsetForward);
        else if (key == "hood_offset_side")
            hoodOffsetSide = readFloat(value, hoodOffsetSide);
        else if (key == "hood_offset_up")
            hoodOffsetUp = readFloat(value, hoodOffsetUp);
        else if (key == "telemetry_log")
            telemetryLog = readBool(value, telemetryLog);
        else if (key == "launch_control")
            launchControl = readBool(value, launchControl);
        else if (key == "launch_rpm")
            launchRpm = readFloat(value, launchRpm);
        else if (key == "brake_strength")
            brakeStrength = readFloat(value, brakeStrength);
        else if (key == "brake_bias")
            brakeBias = readFloat(value, brakeBias);
        else if (key == "mode_button")
            modeButton = readInt(value, modeButton);
        else if (key == "tc_button")
            tcButton = readInt(value, tcButton);
        else if (key == "sc_button")
            scButton = readInt(value, scButton);
        else if (key == "upshift_pad")
            upshiftPad = readInt(value, upshiftPad);
        else if (key == "downshift_pad")
            downshiftPad = readInt(value, downshiftPad);
        else if (key.compare(0, 4, "dev_") == 0) {
            // dev_<slot>_<x|y|s>_<style>
            const std::string::size_type first = key.find('_', 4);
            const std::string::size_type second =
                first == std::string::npos ? std::string::npos
                                           : key.find('_', first + 1);
            if (second != std::string::npos) {
                const int slot = devSlotFromName(key.substr(4, first - 4));
                const char axis = key[first + 1];
                const int style = std::atoi(key.c_str() + second + 1);
                if (slot >= 0 && style >= 0 && style < kHudStyleCount &&
                    (axis == 'x' || axis == 'y' || axis == 's' ||
                     axis == 'r')) {
                    Placement& place = g_devOffset[slot][style];
                    float current = place.x;
                    if (axis == 'y')
                        current = place.y;
                    else if (axis == 's')
                        current = place.size;
                    else if (axis == 'r')
                        current = place.rot;
                    const float parsed =
                        axis == 's'
                            ? clampValue(readFloat(value, current), 0.40f, 3.00f)
                            : (axis == 'r'
                                   ? clampValue(readFloat(value, current),
                                                -180.0f, 180.0f)
                                   : clampValue(readFloat(value, current),
                                                -0.25f, 0.25f));
                    if (axis == 'x')
                        place.x = parsed;
                    else if (axis == 'y')
                        place.y = parsed;
                    else if (axis == 's')
                        place.size = parsed;
                    else
                        place.rot = parsed;
                }
            }
        }
    }

    minRpm = clampValue(minRpm, 0.10f, 0.90f);
    maxRpm = clampValue(maxRpm, 0.20f, 0.95f);
    if (maxRpm < minRpm + 0.05f)
        maxRpm = minRpm + 0.05f;
    if (maxRpm > 0.95f) {
        maxRpm = 0.95f;
        minRpm = maxRpm - 0.05f;
    }
    throttleFloor = clampValue(throttleFloor, 0.0f, 0.50f);
    driveMode = driveMode < 0 || driveMode > 2 ? kModeNormal : driveMode;
    tcMode = tcMode < 0 || tcMode > 3 ? 1 : tcMode;
    scMode = scMode < 0 || scMode > 3 ? 1 : scMode;
    tcCutNormal = clampValue(tcCutNormal, 0.05f, 0.90f);
    tcCutSport = clampValue(tcCutSport, 0.05f, 0.90f);
    scSlipNormal = clampValue(scSlipNormal, 2.0f, 20.0f);
    scSlipSport = clampValue(scSlipSport, 2.0f, 20.0f);
    launchRpm = clampValue(launchRpm, 0.40f, 0.90f);
    brakeStrength = clampValue(brakeStrength, 0.50f, 3.00f);
    brakeBias = clampValue(brakeBias, -1.00f, 1.00f);
    modeButton = drivingoverhaul::padButtonIndexFromInt(modeButton);
    tcButton = drivingoverhaul::padButtonIndexFromInt(tcButton);
    scButton = drivingoverhaul::padButtonIndexFromInt(scButton);
    upshiftPad = drivingoverhaul::padButtonIndexFromInt(upshiftPad);
    downshiftPad = drivingoverhaul::padButtonIndexFromInt(downshiftPad);
    int padBindings[5] = {modeButton, tcButton, scButton, upshiftPad, downshiftPad};
    if (resolvePadBindings(padBindings)) {
        modeButton = padBindings[0];
        tcButton = padBindings[1];
        scButton = padBindings[2];
        upshiftPad = padBindings[3];
        downshiftPad = padBindings[4];
        g_configDirty.store(true);
    }
    hudStyle = hudStyle < 0 || hudStyle >= kHudStyleCount ? 0 : hudStyle;
    if (!hudStyleExists(hudStyle))
        hudStyle = 0;
    speedUnit = speedUnit < 0 || speedUnit > 2 ? 0 : speedUnit;
    twinScale = clampValue(twinScale, 0.50f, 1.50f);
    twinCorner = twinCorner < 0 || twinCorner > 3 ? 0 : twinCorner;
    if (hoodCamKey <= 0 || hoodCamKey > 0xFF)
        hoodCamKey = VK_F10;
    if (hudKey <= 0 || hudKey > 0xFF)
        hudKey = VK_F9;
    if (reservedActionKey(hoodCamKey) || hoodCamKey == hudKey)
        hoodCamKey = VK_F10;
    if (reservedActionKey(hudKey) || hoodCamKey == hudKey)
        hudKey = VK_F9;
    hoodOffsetForward = clampValue(hoodOffsetForward, -1.0f, 3.0f);
    hoodOffsetSide = clampValue(hoodOffsetSide, -1.0f, 1.0f);
    hoodOffsetUp = clampValue(hoodOffsetUp, -0.5f, 1.5f);

    g_minRpm.store(minRpm);
    g_maxRpm.store(maxRpm);
    g_mode.store(driveMode);
    g_manualGear.store(-1);
    g_throttleFloor.store(throttleFloor);
    g_holdFirstGear.store(holdFirst);
    g_upshiftKey.store(upshiftKey);
    g_downshiftKey.store(downshiftKey);
    g_showHud.store(showHud);
    g_tcMode.store(tcMode);
    g_scMode.store(scMode);
    g_tcCutNormal.store(tcCutNormal);
    g_tcCutSport.store(tcCutSport);
    g_scSlipNormal.store(scSlipNormal);
    g_scSlipSport.store(scSlipSport);
    g_hudStyle.store(hudStyle < 0 ? 0
                                 : (hudStyle >= kHudStyleCount ? kHudStyleCount - 1
                                                               : hudStyle));
    g_lockAssistButtons.store(lockAssistButtons);
    std::snprintf(g_dialImagePath, sizeof(g_dialImagePath), "%s",
                  dialImage.c_str());
    std::snprintf(g_clusterImagePath, sizeof(g_clusterImagePath), "%s",
                  clusterImage.c_str());
    std::snprintf(g_tachoImagePath, sizeof(g_tachoImagePath), "%s",
                  tachoImage.c_str());
    std::snprintf(g_amgImagePath, sizeof(g_amgImagePath), "%s",
                  amgImage.c_str());
    std::snprintf(g_amg2ImagePath, sizeof(g_amg2ImagePath), "%s",
                  amg2Image.c_str());
    g_speedUnit.store(speedUnit);
    g_twinScale.store(twinScale);
    g_twinCorner.store(twinCorner);
    g_hoodCamKey.store(hoodCamKey);
    g_hudKey.store(hudKey);
    g_devMode.store(devMode);
    g_clusterProbe.store(clusterProbe);
    g_hoodOffsetForward.store(hoodOffsetForward);
    g_hoodOffsetSide.store(hoodOffsetSide);
    g_hoodOffsetUp.store(hoodOffsetUp);
    g_telemetryEnabled.store(telemetryLog);
    g_launchEnabled.store(launchControl);
    g_launchRpm.store(launchRpm);
    g_brakeStrength.store(brakeStrength);
    g_brakeBias.store(brakeBias);
    g_modeButton.store(modeButton);
    g_tcButton.store(tcButton);
    g_scButton.store(scButton);
    g_upshiftPad.store(upshiftPad);
    g_downshiftPad.store(downshiftPad);
}

void saveConfig() {
    if (g_iniPath[0] == '\0' ||
        !g_configLoaded.load(std::memory_order_relaxed))
        return;

    // Write beside the live file, then replace it, so a crash or a runner
    // closing mid-write cannot leave a truncated settings file.
    const std::string temporary = std::string(g_iniPath) + ".tmp";
    std::ofstream file(temporary, std::ios::trunc);
    if (!file)
        return;

    file << "min_rpm=" << g_minRpm.load() << "\n";
    file << "max_rpm=" << g_maxRpm.load() << "\n";
    file << "drive_mode=" << g_mode.load() << "\n";
    file << "throttle_floor=" << g_throttleFloor.load() << "\n";
    file << "hold_first_gear=" << (g_holdFirstGear.load() ? 1 : 0) << "\n";
    file << "upshift_key=" << g_upshiftKey.load() << "\n";
    file << "downshift_key=" << g_downshiftKey.load() << "\n";
    file << "show_hud=" << (g_showHud.load() ? 1 : 0) << "\n";
    file << "tc_mode=" << g_tcMode.load() << "\n";
    file << "sc_mode=" << g_scMode.load() << "\n";
    file << "tc_cut_normal=" << g_tcCutNormal.load() << "\n";
    file << "tc_cut_sport=" << g_tcCutSport.load() << "\n";
    file << "sc_slip_normal=" << g_scSlipNormal.load() << "\n";
    file << "sc_slip_sport=" << g_scSlipSport.load() << "\n";
    file << "hud_style=" << g_hudStyle.load() << "\n";
    file << "dial_image=" << g_dialImagePath << "\n";
    file << "cluster_image=" << g_clusterImagePath << "\n";
    file << "tacho_image=" << g_tachoImagePath << "\n";
    file << "amg_image=" << g_amgImagePath << "\n";
    file << "amg2_image=" << g_amg2ImagePath << "\n";
    file << "speed_unit=" << g_speedUnit.load() << "\n";
    file << "twin_scale=" << g_twinScale.load() << "\n";
    file << "twin_corner=" << g_twinCorner.load() << "\n";
    file << "hood_cam_key=" << g_hoodCamKey.load() << "\n";
    file << "hud_key=" << g_hudKey.load() << "\n";
    file << "dev_mode=" << (g_devMode.load() ? 1 : 0) << "\n";
    file << "cluster_probe=" << (g_clusterProbe.load() ? 1 : 0) << "\n";
    file << "hood_offset_forward=" << g_hoodOffsetForward.load() << "\n";
    file << "hood_offset_side=" << g_hoodOffsetSide.load() << "\n";
    file << "hood_offset_up=" << g_hoodOffsetUp.load() << "\n";
    file << "telemetry_log=" << (g_telemetryEnabled.load() ? 1 : 0) << "\n";
    file << "launch_control=" << (g_launchEnabled.load() ? 1 : 0) << "\n";
    file << "launch_rpm=" << g_launchRpm.load() << "\n";
    file << "brake_strength=" << g_brakeStrength.load() << "\n";
    file << "brake_bias=" << g_brakeBias.load() << "\n";
    file << "mode_button=" << g_modeButton.load() << "\n";
    file << "lock_assist_buttons=" << (g_lockAssistButtons.load() ? 1 : 0)
         << "\n";
    file << "tc_button=" << g_tcButton.load() << "\n";
    file << "sc_button=" << g_scButton.load() << "\n";
    file << "upshift_pad=" << g_upshiftPad.load() << "\n";
    file << "downshift_pad=" << g_downshiftPad.load() << "\n";
    // Only placements that were actually tuned: a fresh install writes none.
    for (int slot = 0; slot < kSlotCount; ++slot) {
        for (int style = 0; style < kHudStyleCount; ++style) {
            const Placement& place = g_devOffset[slot][style];
            const Placement base = devPlacementDefault(slot, style);
            if (std::fabs(place.x - base.x) < 0.0005f &&
                std::fabs(place.y - base.y) < 0.0005f &&
                std::fabs(place.size - base.size) < 0.005f &&
                std::fabs(place.rot - base.rot) < 0.25f)
                continue;
            file << "dev_" << devSlotName(slot) << "_x_" << style << "="
                 << place.x << "\n";
            file << "dev_" << devSlotName(slot) << "_y_" << style << "="
                 << place.y << "\n";
            file << "dev_" << devSlotName(slot) << "_s_" << style << "="
                 << place.size << "\n";
            file << "dev_" << devSlotName(slot) << "_r_" << style << "="
                 << place.rot << "\n";
        }
    }
    file.flush();
    const bool written = file.good();
    file.close();
    if (!written ||
        !MoveFileExA(temporary.c_str(), g_iniPath,
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temporary.c_str());
    }
}

float vehicleBrake(Entity vehicle);
float vehicleHandbrake(Entity vehicle);
float vehicleSteering(Entity vehicle);
float wheelTraction(Entity vehicle);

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
    while (!expected.empty() && (expected.back() == '\n' || expected.back() == '\r'))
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
                    std::uint32_t model, int gear, int firstGear,
                    int tc, int sc, bool wheelspin) {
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
    g_telemetryFile << drivingoverhaul::telemetryLine(sample);
    g_telemetryFile.flush();
}

void cycleTcMode() {
    g_tcMode.store((g_tcMode.load() + 1) % 4);
    g_configDirty.store(true);
}

void cycleScMode() {
    g_scMode.store((g_scMode.load() + 1) % 4);
    g_configDirty.store(true);
}

void cycleMode() {
    const int next = (g_mode.load(std::memory_order_relaxed) + 1) % 3;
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

void adjustMenuItem(int item, int direction) {
    switch (item) {
    case 0:
        cycleMode();
        break;
    case 1: {
        const float maxRpm = g_maxRpm.load();
        g_minRpm.store(clampValue(g_minRpm.load() + direction * 0.01f,
                                  0.10f, maxRpm - 0.05f));
        g_configDirty.store(true);
        break;
    }
    case 2: {
        const float minRpm = g_minRpm.load();
        g_maxRpm.store(clampValue(g_maxRpm.load() + direction * 0.01f,
                                  minRpm + 0.05f, 0.95f));
        g_configDirty.store(true);
        break;
    }
    case 3:
        g_throttleFloor.store(clampValue(g_throttleFloor.load() + direction * 0.01f,
                                         0.0f, 0.50f));
        g_configDirty.store(true);
        break;
    case 4:
        g_holdFirstGear.store(!g_holdFirstGear.load());
        g_configDirty.store(true);
        break;
    case 5:
    case 6:
        break;
    case 7:
        g_showHud.store(!g_showHud.load());
        g_configDirty.store(true);
        break;
    case 8:
        cycleTcMode();
        break;
    case 9:
        cycleScMode();
        break;
    case 10:
        break;
    case 11:
        break;
    case 12:
        toggleTelemetryLog();
        break;
    case 13:
        g_devMode.store(!g_devMode.load());
        g_configDirty.store(true);
        break;
    case 14:
        g_tcCutNormal.store(clampValue(g_tcCutNormal.load() + direction * 0.01f,
                                       0.05f, 0.90f));
        g_configDirty.store(true);
        break;
    case 15:
        g_tcCutSport.store(clampValue(g_tcCutSport.load() + direction * 0.01f,
                                      0.05f, 0.90f));
        g_configDirty.store(true);
        break;
    case 16:
        g_scSlipNormal.store(clampValue(g_scSlipNormal.load() + direction * 0.5f,
                                        2.0f, 20.0f));
        g_configDirty.store(true);
        break;
    case 17:
        g_scSlipSport.store(clampValue(g_scSlipSport.load() + direction * 0.5f,
                                       2.0f, 20.0f));
        g_configDirty.store(true);
        break;
    case 18:
        g_hudStyle.store(nextHudStyle(g_hudStyle.load(), direction < 0 ? -1 : 1));
        g_configDirty.store(true);
        break;
    case 19:
        if (direction != 0)
            resetConfig();
        break;
    case 20:
        g_launchEnabled.store(!g_launchEnabled.load());
        g_configDirty.store(true);
        break;
    case 21:
        g_launchRpm.store(clampValue(g_launchRpm.load() + direction * 0.01f,
                                     0.40f, 0.90f));
        g_configDirty.store(true);
        break;
    case 22:
        g_speedUnit.store((g_speedUnit.load() + 1) % 3);
        g_configDirty.store(true);
        break;
    case 23:
        g_brakeStrength.store(clampValue(g_brakeStrength.load() + direction * 0.05f,
                                         0.50f, 3.00f));
        g_configDirty.store(true);
        break;
    case 24:
        g_brakeBias.store(clampValue(g_brakeBias.load() + direction * 0.05f,
                                     -1.00f, 1.00f));
        g_configDirty.store(true);
        break;
    case 25:
        g_lockAssistButtons.store(!g_lockAssistButtons.load());
        g_configDirty.store(true);
        break;
    case 31:
        g_twinScale.store(clampValue(g_twinScale.load() + direction * 0.05f,
                                     0.50f, 1.50f));
        g_configDirty.store(true);
        break;
    case 32:
        g_twinCorner.store((g_twinCorner.load() + (direction >= 0 ? 1 : 3)) % 4);
        g_configDirty.store(true);
        break;
    case 26:
        g_modeButton.store((g_modeButton.load() + 1) %
                           drivingoverhaul::kPadButtonCount);
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 27:
        g_tcButton.store((g_tcButton.load() + 1) %
                         drivingoverhaul::kPadButtonCount);
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 28:
        g_scButton.store((g_scButton.load() + 1) %
                         drivingoverhaul::kPadButtonCount);
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 29:
        g_upshiftPad.store((g_upshiftPad.load() + 1) %
                           drivingoverhaul::kPadButtonCount);
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 30:
        g_downshiftPad.store((g_downshiftPad.load() + 1) %
                             drivingoverhaul::kPadButtonCount);
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    default:
        break;
    }
}

// What Enter does on a row. The keyboard handler and the pad's RB+A both land
// here, so the two input paths cannot disagree about what a row means.
void activateMenuItem(int item, bool fromPad) {
    if (item < 0)
        return;
    if (item == 0 || item == 1 || item == 2 || item == 3 || item == 4 ||
        item == 8 || item == 9 || item == 13 || item == 20 || item == 21 ||
        item == 22 || item == 23 || item == 24 || item == 26 || item == 27 ||
        item == 28 || item == 29 || item == 30 || (item >= 14 && item <= 18)) {
        adjustMenuItem(item, 1);
    } else if (item == 5 || item == 6 || item == 10 || item == 11) {
        g_bindingItem.store(item, std::memory_order_relaxed);
        // A pad cannot name a keyboard key, so say so instead of leaving the
        // row sitting on "Press..." until the player guesses.
        if (fromPad)
            notify(
                "Driving Overhaul: press the key on the keyboard to bind");
    } else if (item == 7) {
        toggleHud();
    } else if (item == 12) {
        toggleTelemetryLog();
    } else if (item == 19) {
        resetConfig();
    }
}

// The player's gearbox is the one whose update throttle follows the pad's RT.
// This is the same signal Manual-6 uses; it is distinctive at part throttle.
bool seeGearbox(void* gearbox, float throttle, float rt, bool cut) {
    // Launch control clamps the throttle input while it holds the revs, which
    // breaks the "gearbox throttle follows RT" test. Freezing identification
    // keeps the engine-speed feed alive for as long as the launch is active.
    const int launch = g_launchState.load(std::memory_order_relaxed);
    if (launch == static_cast<int>(drivingoverhaul::LaunchState::Armed) ||
        launch == static_cast<int>(drivingoverhaul::LaunchState::Holding) ||
        launch == static_cast<int>(drivingoverhaul::LaunchState::Launched))
        return g_playerGearbox == gearbox;

    const uint64_t now = GetTickCount64();

    int kept = 0;
    for (int i = 0; i < g_candidateCount; ++i) {
        if (now - g_candidates[i].seen < 2000)
            g_candidates[kept++] = g_candidates[i];
    }
    g_candidateCount = kept;

    if (g_playerGearbox != nullptr) {
        bool present = false;
        for (int i = 0; i < g_candidateCount; ++i) {
            if (g_candidates[i].gearbox == g_playerGearbox)
                present = true;
        }
        if (!present)
            g_playerGearbox = nullptr;
    }

    int at = -1;
    for (int i = 0; i < g_candidateCount; ++i) {
        if (g_candidates[i].gearbox == gearbox) {
            at = i;
            break;
        }
    }
    if (at < 0) {
        if (g_candidateCount >= kMaxCandidates)
            return false;
        at = g_candidateCount++;
        g_candidates[at] = {gearbox, 0, now};
    }

    int gain;
    if (rt > 0.05f && rt < 0.95f) {
        gain = std::fabs(throttle - rt) < 0.1f ? 3 : -1;
    } else if (rt <= 0.05f) {
        gain = throttle < 0.05f ? 1 : (throttle > 0.3f ? -1 : 0);
    } else {
        gain = throttle > 0.9f ? 1 : -1;
    }

    // A shut throttle under a pressed trigger is the game shifting or limiting.
    if (gain < 0 && cut && throttle < 0.05f)
        gain = 0;

    Candidate& candidate = g_candidates[at];
    candidate.seen = now;

    const uint32_t cost = (g_playerGearbox == gearbox) ? 4 : kNeeded;
    if (gain > 0) {
        candidate.score += static_cast<uint32_t>(gain);
        if (candidate.score > kNeeded * 4)
            candidate.score = kNeeded * 4;
    } else if (gain < 0) {
        candidate.score = candidate.score > cost ? candidate.score - cost : 0;
    }

    if (g_playerGearbox == gearbox && candidate.score < kNeeded / 2)
        g_playerGearbox = nullptr;

    if (g_playerGearbox == nullptr && candidate.score >= kNeeded) {
        uint32_t best = 0;
        for (int i = 0; i < g_candidateCount; ++i) {
            if (g_candidates[i].score > best)
                best = g_candidates[i].score;
        }
        if (candidate.score >= best)
            g_playerGearbox = gearbox;
    }

    return g_playerGearbox == gearbox;
}

bool validPointer(const void* pointer) {
    const uintptr_t value = reinterpret_cast<uintptr_t>(pointer);
    return value >= 0x10000 && (value >> 47) == 0;
}

bool readRatio(void* gearbox, int index, float& ratio) {
    const void* table = loadValue<const void*>(gearbox, kRatiosOffset);
    if (!validPointer(table) || index < 0)
        return false;

    const float* values = static_cast<const float*>(table);
    std::memcpy(&ratio, values + index, sizeof(ratio));
    return std::isfinite(ratio) && ratio > 0.0f;
}

bool safeDownshift(void* gearbox, int engaged, int target,
                   float engineSpeed, float redline) {
    float currentRatio = 0.0f;
    float targetRatio = 0.0f;
    if (!readRatio(gearbox, engaged, currentRatio) ||
        !readRatio(gearbox, target, targetRatio))
        return true;  // Unknown ratios: let the game's rev limiter decide.

    if (redline <= 0.0f || currentRatio <= 0.0f)
        return true;

    const float after = engineSpeed * targetRatio / currentRatio;
    return after <= 1.15f * redline;
}

void hookGearbox(void* gearbox, float throttle, float idle,
                 float redline, float engineSpeed,
                 uint64_t arg6, uint64_t arg7, uint64_t arg8,
                 uint64_t arg9, uint64_t arg10, uint64_t arg11,
                 uint64_t arg12, uint64_t arg13, uint64_t arg14) {
    int savedHighest = 0;
    int savedLowest = 0;
    bool patchedHighest = false;
    bool patchedLimits = false;

    if (gearbox != nullptr) {
        const int engaged = loadValue<int>(gearbox, kEngagedOffset);
        const int wanted = loadValue<int>(gearbox, kWantedOffset);
        const int highest = loadValue<int>(gearbox, kHighestOffset);
        const int lowest = loadValue<int>(gearbox, kLowestOffset);
        const int first = loadValue<int>(gearbox, kFirstOffset);

        const bool cut = engaged != wanted ||
                         (redline > 0.0f && engineSpeed >= 0.95f * redline);

        const bool player = seeGearbox(
            gearbox, throttle, g_rightTrigger.load(std::memory_order_relaxed), cut);

        if (player && g_inVehicle.load(std::memory_order_relaxed)) {
            const int mode = g_mode.load(std::memory_order_relaxed);
            const float rpmShare = redline > 0.0f ? engineSpeed / redline : NAN;

            g_telemetryGear.store(engaged, std::memory_order_relaxed);
            g_telemetryFirst.store(first, std::memory_order_relaxed);
            g_telemetryRpm.store(rpmShare, std::memory_order_relaxed);
            g_telemetryThrottle.store(throttle, std::memory_order_relaxed);

            if (mode == kModeManual) {
                const int gears = loadValue<int>(gearbox, kGearsOffset);
                const int reverse = loadValue<int>(gearbox, kReverseOffset);
                int top = gears > 0 ? gears - 1 : first;
                if (top > highest)
                    top = highest;
                if (top < first)
                    top = first;

                int manual = g_manualGear.load(std::memory_order_relaxed);
                if (g_manualGearbox != gearbox) {
                    g_manualGearbox = gearbox;
                    manual = engaged >= first ? engaged : first;
                }
                if (manual < first)
                    manual = engaged >= first ? engaged : first;
                if (manual > top)
                    manual = top;
                if (manual < first)
                    manual = first;

                if (manual < engaged && !cut &&
                    !safeDownshift(gearbox, engaged, manual, engineSpeed, redline)) {
                    manual = engaged;
                    g_manualRefused.store(true, std::memory_order_relaxed);
                }

                g_manualGear.store(manual, std::memory_order_relaxed);

                savedHighest = highest;
                savedLowest = lowest;

                int newLowest = manual;
                if (manual == first && reverse >= 0 && reverse < first)
                    newLowest = lowest < reverse ? lowest : reverse;

                storeValue<int>(gearbox, kHighestOffset, manual);
                storeValue<int>(gearbox, kLowestOffset, newLowest);
                patchedLimits = true;
            } else if (mode == kModeSport) {
                drivingoverhaul::ShiftInput in;
                in.engagedGear = engaged;
                in.firstGear = first;
                in.rpmShare = rpmShare;
                in.throttle = throttle;
                in.shiftUnderway = cut;

                drivingoverhaul::ShiftConfig config;
                config.minRpm = g_minRpm.load(std::memory_order_relaxed);
                config.maxRpm = g_maxRpm.load(std::memory_order_relaxed);
                config.throttleFloor = g_throttleFloor.load(std::memory_order_relaxed);
                config.holdFirstGear = g_holdFirstGear.load(std::memory_order_relaxed);

                // A car that is still at idle is engaging its clutch from a
                // standstill; leave that alone regardless of the gear setting.
                const bool movingForward = engineSpeed > idle * 1.2f;
                if (movingForward &&
                    drivingoverhaul::shouldHoldGear(in, config) &&
                    highest >= engaged) {
                    savedHighest = highest;
                    storeValue<int>(gearbox, kHighestOffset, engaged);
                    patchedHighest = true;

                    const uint64_t now = GetTickCount64();
                    if (now - g_lastHoldLog >= 1000) {
                        g_lastHoldLog = now;
                        char message[160];
                        std::snprintf(message, sizeof(message),
                                      "Driving Overhaul: hold gear=%d rpm=%.2f throttle=%.2f",
                                      engaged, rpmShare, throttle);
                        logLine(message);
                    }
                }
            }
        }
    }

    if (g_original != nullptr) {
        g_original(gearbox, throttle, idle, redline, engineSpeed,
                   arg6, arg7, arg8, arg9, arg10, arg11, arg12, arg13, arg14);
    }

    // Put the game's own limits back before the drivetrain update reads them.
    if (patchedLimits) {
        storeValue<int>(gearbox, kHighestOffset, savedHighest);
        storeValue<int>(gearbox, kLowestOffset, savedLowest);
    } else if (patchedHighest) {
        storeValue<int>(gearbox, kHighestOffset, savedHighest);
    }
}

bool installHook() {
    if (getGameVersion() != kGameTimestamp) {
        logLine("Driving Overhaul: unsupported game build; hook not installed");
        return false;
    }

    void* base = getGameBase();
    if (base == nullptr)
        return false;

    auto* target = static_cast<unsigned char*>(base) + kGearboxUpdateRva;
    static const unsigned char prologue[8] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54
    };

    if (std::memcmp(target, prologue, sizeof(prologue)) != 0) {
        logLine("Driving Overhaul: gearbox prologue mismatch; hook not installed");
        return false;
    }

    if (MH_Initialize() != MH_OK) {
        logLine("Driving Overhaul: MH_Initialize failed");
        return false;
    }

    if (MH_CreateHook(target,
                      reinterpret_cast<LPVOID>(&hookGearbox),
                      reinterpret_cast<LPVOID*>(&g_original)) != MH_OK) {
        MH_Uninitialize();
        logLine("Driving Overhaul: MH_CreateHook failed");
        return false;
    }

    if (g_original == nullptr) {
        MH_RemoveHook(target);
        MH_Uninitialize();
        logLine("Driving Overhaul: MH_CreateHook gave no trampoline");
        return false;
    }

    if (MH_EnableHook(target) != MH_OK) {
        MH_RemoveHook(target);
        MH_Uninitialize();
        logLine("Driving Overhaul: MH_EnableHook failed");
        return false;
    }

    char message[160];
    std::snprintf(message, sizeof(message),
                  "Driving Overhaul: gearbox hook installed (original %p)", g_original);
    logLine(message);

    g_target = target;
    g_hookEnabled = true;
    return true;
}

void removeHook() {
    if (!g_hookEnabled)
        return;

    g_hookEnabled = false;
    MH_DisableHook(g_target);
    MH_RemoveHook(g_target);
    MH_Uninitialize();
    logLine("Driving Overhaul: gearbox hook removed");
}

void stopHoodCam() {
    if (g_hoodCam >= 0) {
        CAM::SET_CAM_ACTIVE(g_hoodCam, FALSE);
        CAM::DESTROY_CAM(g_hoodCam, FALSE);
        g_hoodCam = -1;
    }
    g_hoodCamActive = false;
    g_hoodCamVehicle = Entity{};
    CAM::RENDER_SCRIPT_CAMS(FALSE, TRUE, 250, TRUE, FALSE, 0);
}

// key is what decides "already logged": the logged detail carries a live
// distance, so comparing the detail itself logs every frame the car moves.
void logHoodPlacement(const char* key, const char* detail) {
    static char logged[96] = {};
    if (std::strcmp(logged, key) == 0)
        return;
    std::snprintf(logged, sizeof(logged), "%s", key);

    char message[160];
    std::snprintf(message, sizeof(message),
                  "Driving Overhaul: hood camera %s", detail);
    logLine(message);
}

Vector3 hoodCamPosition(Entity vehicle) {
    const Vector3 forward = ENTITY::GET_ENTITY_FORWARD_VECTOR(vehicle);
    const Vector3 right{forward.y, -forward.x, 0.0f};
    const float forwardOffset = g_hoodOffsetForward.load();
    const float sideOffset = g_hoodOffsetSide.load();
    const float upOffset = g_hoodOffsetUp.load();
    const Vector3 centre = ENTITY::GET_ENTITY_COORDS(vehicle, TRUE);

    drivingoverhaul::HoodBoneSample samples[drivingoverhaul::kHoodBoneCount];
    int sampleCount = 0;
    for (int i = 0; i < drivingoverhaul::kHoodBoneCount; ++i) {
        const auto& candidate = drivingoverhaul::kHoodBones[i];
        const int bone = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(
            vehicle, static_cast<int>(drivingoverhaul::joaat(candidate.name)));
        if (bone < 0)
            continue;
        samples[sampleCount] = drivingoverhaul::HoodBoneSample{
            candidate.name, candidate.mustBeForward,
            ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(vehicle, bone)};
        ++sampleCount;
    }

    const int chosen = drivingoverhaul::chooseHoodBone(samples, sampleCount,
                                                       centre, forward);
    if (chosen >= 0) {
        // A rear-engined car resolves to boot/trunk here: its luggage lid is the
        // front lid, which is why a bonnet bone alone left the camera at the back
        // of those models. Logged once per bone so a drive names the mount.
        char detail[96];
        std::snprintf(detail, sizeof(detail), "bone %s (%+.2f m ahead of centre)",
                      samples[chosen].name,
                      drivingoverhaul::longitudinalOffset(samples[chosen].position,
                                                          centre, forward));
        logHoodPlacement(samples[chosen].name, detail);

        Vector3 position = samples[chosen].position;
        position.x += forward.x * forwardOffset + right.x * sideOffset;
        position.y += forward.y * forwardOffset + right.y * sideOffset;
        position.z += upOffset;
        return position;
    }

    // Fallback for models without a front lid bone. The configured offsets are
    // applied to this fixed base too, so dev mode still has an effect.
    logHoodPlacement("none", "no front lid bone; using the fixed offset");
    const auto setup = drivingoverhaul::hoodCamSetup();
    return Vector3{centre.x + forward.x * (setup.offset.y + forwardOffset) +
                       right.x * sideOffset,
                   centre.y + forward.y * (setup.offset.y + forwardOffset) +
                       right.y * sideOffset,
                   centre.z + setup.offset.z + upOffset};
}

bool cameraNativesAvailable() {
    static const bool available =
        nativeExists(0x15B993B9A8320786ull) != 0 &&
        nativeExists(0x9EC7FF3778D6A435ull) != 0 &&
        nativeExists(0x611B6219061182BEull) != 0 &&
        nativeExists(0xF52878E69C20597Eull) != 0 &&
        nativeExists(0x1B6BD1B0CCD7EE98ull) != 0 &&
        nativeExists(0x2802AEBAB1981F49ull) != 0;
    return available;
}

bool startHoodCam(Entity vehicle) {
    if (!cameraNativesAvailable()) {
        logLine("Driving Overhaul: camera natives unavailable; hood camera disabled");
        return false;
    }
    if (!vehicle.valid() || !ENTITY::DOES_ENTITY_EXIST(vehicle))
        return false;

    const char* candidates[] = {"DEFAULT_SCRIPTED_CAMERA",
                                "DEFAULT_SCRIPTED_FLY_CAMERA"};
    const auto setup = drivingoverhaul::hoodCamSetup();

    for (const char* name : candidates) {
        const int cam = CAM::CREATE_CAMERA(drivingoverhaul::joaat(name), FALSE);
        if (cam < 0)
            continue;

        CAM::SET_CAM_COORD(cam, hoodCamPosition(vehicle), FALSE);
        CAM::SET_CAM_ROT(cam, ENTITY::GET_ENTITY_ROTATION(vehicle, 2), 2, FALSE);
        CAM::SET_CAM_FOV(cam, setup.fov);
        CAM::SET_CAM_ACTIVE(cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);

        // A bad camera hash returns a handle that never renders. Wait for a
        // frame window, then reject it rather than leaving a black screen.
        WAIT(400);
        if (CAM::IS_CAM_RENDERING(cam)) {
            g_hoodCam = cam;
            g_hoodCamActive = true;
            g_hoodCamVehicle = vehicle;
            return true;
        }

        CAM::SET_CAM_ACTIVE(cam, FALSE);
        CAM::DESTROY_CAM(cam, FALSE);
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    }

    return false;
}

void onUnload() {
    stopHoodCam();
    saveConfig();
    closeTelemetry();
    drivingoverhaul::stopUpdateCheck();
    removeHook();
}

enum MenuPage {
    kPageDrive = 0,
    kPageAssists = 1,
    kPageBrakes = 2,
    kPageDisplay = 3,
    kPageControls = 4,
    kPageSystem = 5,
    kPageCount = 6
};

// Six tabs, the grouping the player already knows: gearbox, assists, brakes,
// HUD, bindings and the install itself. Every tab fits the eight-row panel, so
// none of them scrolls; the window code stays for the tabs that will grow
// (ABS, presets) rather than being re-invented then.
constexpr int kMenuCapacity = 24;
constexpr int kMenuVisibleRows = 8;
constexpr int kPageItems[kPageCount][kMenuCapacity] = {
    {0, 1, 2, 3, 4, 5, 6, -1, -1, -1, -1, -1,
     -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    {8, 9, 20, 21, 14, 15, 16, 17, -1, -1, -1, -1,
     -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    {23, 24, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
     -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    {7, 10, 11, 18, 22, 31, 32, 12, 13, -1, -1, -1,
     -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    {25, 26, 27, 28, 29, 30, -1, -1, -1, -1, -1, -1,
     -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    {19, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
     -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}};
constexpr const char* kPageNames[kPageCount] = {
    "Drive", "Assists", "Brakes", "Display", "Controls", "System"};

int pageItemCount(int page) {
    if (page < 0 || page >= kPageCount)
        return 0;
    int count = 0;
    while (count < kMenuCapacity && kPageItems[page][count] >= 0)
        ++count;
    return count;
}

int pageItemAt(int page, int index) {
    if (page < 0 || page >= kPageCount || index < 0)
        return -1;
    return index < pageItemCount(page) ? kPageItems[page][index] : -1;
}

// The selection is an absolute index within the tab; the scroll offset only
// decides which rows are drawn. Called after every index or tab change, so the
// window follows the selection in both directions and never runs past the end.
void scrollToSelection() {
    const int count = pageItemCount(g_menuPage.load(std::memory_order_relaxed));
    if (count <= 0) {
        g_menuIndex.store(0, std::memory_order_relaxed);
        g_menuScroll.store(0, std::memory_order_relaxed);
        return;
    }

    int selected = g_menuIndex.load(std::memory_order_relaxed);
    if (selected < 0)
        selected = 0;
    if (selected > count - 1)
        selected = count - 1;

    int offset = g_menuScroll.load(std::memory_order_relaxed);
    if (selected < offset)
        offset = selected;
    if (selected >= offset + kMenuVisibleRows)
        offset = selected - kMenuVisibleRows + 1;

    const int maxOffset =
        count > kMenuVisibleRows ? count - kMenuVisibleRows : 0;
    if (offset < 0)
        offset = 0;
    if (offset > maxOffset)
        offset = maxOffset;

    g_menuIndex.store(selected, std::memory_order_relaxed);
    g_menuScroll.store(offset, std::memory_order_relaxed);
}

void moveMenuSelection(int delta) {
    const int count = pageItemCount(g_menuPage.load(std::memory_order_relaxed));
    if (count <= 0)
        return;
    const int selected = g_menuIndex.load(std::memory_order_relaxed);
    int next = (selected + delta) % count;
    if (next < 0)
        next += count;
    g_menuIndex.store(next, std::memory_order_relaxed);
    scrollToSelection();
}

void changeMenuTab(int delta) {
    const int page = g_menuPage.load(std::memory_order_relaxed);
    int next = (page + delta) % kPageCount;
    if (next < 0)
        next += kPageCount;
    g_menuPage.store(next, std::memory_order_relaxed);
    g_menuIndex.store(0, std::memory_order_relaxed);
    g_menuScroll.store(0, std::memory_order_relaxed);
}

int currentMenuItem() {
    return pageItemAt(g_menuPage.load(std::memory_order_relaxed),
                      g_menuIndex.load(std::memory_order_relaxed));
}

// B+A opens and closes the menu, so it never needs the keyboard. B and A are the
// two face buttons ViceHook can keep from the game, so the combo is silent: no
// jump, no weapon. Fired on the A rising edge with B held.
void handleMenuPadToggle(const VhPad& pad, bool seated) {
    static bool aHeld = false;
    const bool modifier = drivingoverhaul::padButtonDown(
        pad.buttons, drivingoverhaul::kPadButtonMenuModifier);
    const bool aDown = drivingoverhaul::padButtonDown(
        pad.buttons, drivingoverhaul::kPadButtonMenuButton);
    if (aDown && !aHeld && modifier) {
        const bool open = !g_menuOpen.load(std::memory_order_relaxed);
        g_menuOpen.store(open, std::memory_order_relaxed);
        blockGameInput(VH_BLOCK_PAD_NAV);
        // Say it out loud. Otherwise the menu opens on foot, ignores the d-pad
        // and looks broken rather than gated.
        if (open && !seated)
            notify(
                "Driving Overhaul: sit in a car to change settings");
    }
    aHeld = aDown;
}

// Menu control on the pad. While the menu is open the game loses the d-pad and
// A/B every frame (a blockGameInput call lapses on its own), so those presses
// steer the menu only: the d-pad selects a row and changes its value, RB+X
// activates it the way Enter does on the keyboard. Buttons are edge triggered,
// so holding one does not repeat. RB + d-pad right is ViceMenu's own combo and
// still opens ViceMenu on the way through; everything else lands here.
void handleMenuPad(const VhPad& pad, bool seated) {
    blockGameInput(VH_BLOCK_PAD_NAV);

    // Edits need a car. On foot the presses are still consumed and their edges
    // tracked, so a button held while walking cannot fire the moment the player
    // gets in, but nothing changes.
    const bool editAllowed = drivingoverhaul::padMenuEditAllowed(seated);

    struct MenuPadButton {
        int index;
        bool held;
    };
    static MenuPadButton buttons[] = {
        {drivingoverhaul::kPadButtonMenuUp, false},
        {drivingoverhaul::kPadButtonMenuDown, false},
        {drivingoverhaul::kPadButtonMenuLeft, false},
        {drivingoverhaul::kPadButtonMenuRight, false},
        {drivingoverhaul::kPadButtonMenuButton, false}};

    // Everything here rides on B, one of the pad buttons ViceHook blocks from
    // the game while the menu is open. RB/LB are not blockable - a bumper tab
    // means a fired weapon on foot - so the bumpers stay out of the menu.
    const bool modifier = drivingoverhaul::padButtonDown(
        pad.buttons, drivingoverhaul::kPadButtonMenuModifier);
    const bool tabModifier = modifier;
    for (MenuPadButton& button : buttons) {
        const bool down =
            drivingoverhaul::padButtonDown(pad.buttons, button.index);
        // Attempting a change on foot says why nothing happened, once every few
        // seconds rather than on every press.
        if (down && !button.held && !editAllowed) {
            static uint64_t lastNotice = 0;
            const uint64_t now = GetTickCount64();
            if (now - lastNotice > 3000) {
                lastNotice = now;
                notify(
                    "Driving Overhaul: sit in a car to change settings");
            }
        }
        if (down && !button.held && editAllowed) {
            if (button.index == drivingoverhaul::kPadButtonMenuUp)
                moveMenuSelection(-1);
            else if (button.index == drivingoverhaul::kPadButtonMenuDown)
                moveMenuSelection(1);
            else if (button.index == drivingoverhaul::kPadButtonMenuLeft) {
                if (tabModifier)
                    changeMenuTab(-1);
                else if (!modifier)
                    adjustMenuItem(currentMenuItem(), -1);
            } else if (button.index == drivingoverhaul::kPadButtonMenuRight) {
                if (tabModifier)
                    changeMenuTab(1);
                else if (!modifier)
                    adjustMenuItem(currentMenuItem(), 1);
            }
            else if (!modifier)
                // RB+A is the open/close toggle and is handled before this, so
                // A only lands here as Enter.
                activateMenuItem(currentMenuItem(), true);
        }
        button.held = down;
    }
}

void drawMenu() {
    const float x = 0.03f;
    const float y = 0.13f;
    const float w = 0.44f;
    const float h = 0.36f;

    drawRect(x - 0.003f, y - 0.003f, w + 0.006f, h + 0.006f, 0x000000B0);
    drawRect(x, y, w, h, 0x0B0D10F2);
    drawRect(x, y, w, 0.003f, 0xE8C56AFF);
    drawText("Driving Overhaul", x + 0.014f, y + 0.012f, 0.022f, 0xFFFFFFFF, 0);
    drawText("SETTINGS", x + w - 0.014f, y + 0.014f, 0.008f, 0x7A8494FF, 2);

    const int page = g_menuPage.load(std::memory_order_relaxed);
    const float tabX = x + 0.012f;
    const float tabW = (w - 0.024f) / static_cast<float>(kPageCount);
    for (int p = 0; p < kPageCount; ++p) {
        const float tx = tabX + static_cast<float>(p) * tabW;
        const bool active = p == page;
        drawRect(tx, y + 0.040f, tabW - 0.004f, 0.020f,
                 active ? 0xE8C56AFF : 0x1A1E24EE);
        drawText(kPageNames[p], tx + (tabW - 0.004f) * 0.5f, y + 0.044f,
                 0.012f, active ? 0x101418FF : 0xAFC0D6FF, 1);
    }

    const int selected = g_menuIndex.load(std::memory_order_relaxed);
    const int binding = g_bindingItem.load(std::memory_order_relaxed);
    const int count = pageItemCount(page);
    const int scroll = g_menuScroll.load(std::memory_order_relaxed);
    const int lastVisible =
        scroll + kMenuVisibleRows > count ? count : scroll + kMenuVisibleRows;
    for (int i = scroll; i < lastVisible; ++i) {
        const int item = pageItemAt(page, i);
        const float lineY = y + 0.078f + static_cast<float>(i - scroll) * 0.030f;
        if (i == selected)
            drawRect(x + 0.008f, lineY - 0.003f, w - 0.016f, 0.026f,
                     0x1C222BFF);
        if (i == selected)
            drawRect(x + 0.008f, lineY - 0.003f, 0.003f, 0.026f,
                     0xE8C56AFF);

        char value[32] = {};
        char labelBuffer[32] = {};
        const char* label = "";
        switch (item) {
        case 0:
            label = "Drive mode";
            std::snprintf(value, sizeof(value), "%s",
                          g_mode.load(std::memory_order_relaxed) == kModeManual
                              ? "Manual"
                              : (g_mode.load(std::memory_order_relaxed) == kModeSport
                                     ? "Sport"
                                     : "Normal"));
            break;
        case 1:
            label = "Min shift RPM";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_minRpm.load(std::memory_order_relaxed));
            break;
        case 2:
            label = "Max shift RPM";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_maxRpm.load(std::memory_order_relaxed));
            break;
        case 3:
            label = "Throttle floor";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_throttleFloor.load(std::memory_order_relaxed));
            break;
        case 4:
            label = "Hold first gear";
            std::snprintf(value, sizeof(value), "%s",
                          g_holdFirstGear.load(std::memory_order_relaxed) ? "Yes"
                                                                        : "No");
            break;
        case 5:
            label = "Upshift key";
            if (binding == 5)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_upshiftKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 6:
            label = "Downshift key";
            if (binding == 6)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_downshiftKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 7:
            label = "Show HUD";
            std::snprintf(value, sizeof(value), "%s",
                          g_showHud.load(std::memory_order_relaxed) ? "Yes" : "No");
            break;
        case 8:
            label = "Traction control";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::assistModeName(
                              drivingoverhaul::assistModeFromInt(g_tcMode.load())));
            break;
        case 9:
            label = "Stability control";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::assistModeName(
                              drivingoverhaul::assistModeFromInt(g_scMode.load())));
            break;
        case 10:
            label = "Hood camera key";
            if (binding == 10)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_hoodCamKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 11:
            label = "HUD key";
            if (binding == 11)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_hudKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 12:
            label = "Telemetry log";
            std::snprintf(value, sizeof(value), "%s",
                          g_telemetryEnabled.load(std::memory_order_relaxed)
                              ? "Yes"
                              : "No");
            break;
        case 13:
            label = "Dev mode";
            std::snprintf(value, sizeof(value), "%s",
                          g_devMode.load(std::memory_order_relaxed) ? "Yes" : "No");
            break;
        case 14:
            label = "TC cut Normal";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_tcCutNormal.load(std::memory_order_relaxed));
            break;
        case 15:
            label = "TC cut Sport";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_tcCutSport.load(std::memory_order_relaxed));
            break;
        case 16:
            label = "SC slip Normal";
            std::snprintf(value, sizeof(value), "%.1f",
                          g_scSlipNormal.load(std::memory_order_relaxed));
            break;
        case 17:
            label = "SC slip Sport";
            std::snprintf(value, sizeof(value), "%.1f",
                          g_scSlipSport.load(std::memory_order_relaxed));
            break;
        case 18: {
            label = "HUD style";
            // The name table lives in hudStyleName() beside the count constant.
            const int style = g_hudStyle.load(std::memory_order_relaxed);
            const char* styleName = hudStyleName(style);
            std::snprintf(value, sizeof(value), "%s",
                          styleName != nullptr ? styleName : "-");
            break;
        }
        case 19:
            label = "Reset defaults";
            std::snprintf(value, sizeof(value), "Enter");
            break;
        case 20:
            label = "Launch control";
            std::snprintf(value, sizeof(value), "%s",
                          g_launchEnabled.load(std::memory_order_relaxed) ? "On"
                                                                         : "Off");
            break;
        case 21:
            label = "Launch RPM";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_launchRpm.load(std::memory_order_relaxed));
            break;
        case 22: {
            label = "Speed unit";
            const int unit = g_speedUnit.load(std::memory_order_relaxed);
            std::snprintf(value, sizeof(value), "%s",
                          unit == 1 ? "KM/H" : (unit == 2 ? "MPH" : "Auto"));
            break;
        }
        case 23:
            label = "Brake strength";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_brakeStrength.load(std::memory_order_relaxed));
            break;
        case 24:
            label = "Brake bias";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_brakeBias.load(std::memory_order_relaxed));
            break;
        case 31:
            label = "Dial size";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_twinScale.load(std::memory_order_relaxed));
            break;
        case 32: {
            label = "Dial corner";
            const int corner = g_twinCorner.load(std::memory_order_relaxed);
            std::snprintf(value, sizeof(value), "%s",
                          corner == 1 ? "Bottom left"
                                      : (corner == 2 ? "Top right"
                                                     : (corner == 3 ? "Top left"
                                                                    : "Bottom right")));
            break;
        }
        case 25:
            label = "Lock TC/SC pad";
            std::snprintf(value, sizeof(value), "%s",
                          g_lockAssistButtons.load(std::memory_order_relaxed)
                              ? "On"
                              : "Off");
            break;
        case 26:
            label = "Mode pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_modeButton.load(std::memory_order_relaxed)));
            break;
        case 27:
            label = "TC pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_tcButton.load(std::memory_order_relaxed)));
            break;
        case 28:
            label = "SC pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_scButton.load(std::memory_order_relaxed)));
            break;
        case 29:
            label = "Upshift pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_upshiftPad.load(std::memory_order_relaxed)));
            break;
        case 30:
            label = "Downshift pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_downshiftPad.load(std::memory_order_relaxed)));
            break;
        default:
            break;
        }

        if (item < 0)
            continue;
        const uint32_t labelColour =
            i == selected ? 0xFFFFFFFF : 0xC3CBD6FF;
        drawText(label, x + 0.020f, lineY, 0.016f, labelColour, 0);
        drawText(value, x + w - 0.020f, lineY, 0.016f, 0xE8C56AFF, 2);
    }

    drawRect(x + 0.014f, y + h - 0.034f, w - 0.028f, 0.001f, 0x2B2E33FF);
    // On foot the pad can close the menu but not edit it, so say that instead of
    // advertising keys that do nothing.
    if (g_inVehicle.load(std::memory_order_relaxed))
        drawText("Up/Dn select  L/R value  A enter  B+L/R tab  B+A close",
                 x + 0.014f, y + h - 0.024f, 0.011f, 0x7A8494FF, 0);
    else
        drawText("In a car to change settings  keyboard works  B+A close",
                 x + 0.014f, y + h - 0.024f, 0.011f, 0x7A8494FF, 0);
    // Long tabs scroll instead of growing past the panel; the counter is the
    // only cue that there are more rows in the direction you are not seeing.
    if (count > kMenuVisibleRows) {
        char counter[16];
        std::snprintf(counter, sizeof(counter), "%d/%d", selected + 1, count);
        drawText(counter, x + w - 0.014f, y + h - 0.024f, 0.011f, 0x7A8494FF, 2);
    }

    // Tooltip for the selected row. It sits under the panel instead of inside
    // it: two lines of explanation never fit between the last row and the key
    // hint, and growing the panel would push the rows off the same footprint.
    {
        char lines[3][drivingoverhaul::kMenuHelpMaxChars];
        const int lineCount = drivingoverhaul::wrapHelp(
            drivingoverhaul::menuItemHelp(currentMenuItem()), lines, 3, 58);
        if (lineCount > 0) {
            const float tipX = x;
            const float tipY = y + h + 0.006f;
            const float tipH = 0.012f + static_cast<float>(lineCount) * 0.017f;
            drawRect(tipX - 0.003f, tipY - 0.003f, w + 0.006f, tipH + 0.006f,
                     0x00000090);
            drawRect(tipX, tipY, w, tipH, 0x14181EEE);
            drawRect(tipX, tipY, 0.002f, tipH, 0xE8C56AFF);
            for (int line = 0; line < lineCount; ++line)
                drawText(lines[line], tipX + 0.010f,
                         tipY + 0.006f + static_cast<float>(line) * 0.017f,
                         0.009f, 0xAFC0D6FF, 0);
        }
    }
}

uint32_t assistColour(int mode) {
    switch (mode) {
    case 1:
        return 0x32D74BFF;
    case 2:
        return 0xFF8C00FF;
    case 3:
        return 0xFF453AFF;
    default:
        return 0x7A8494FF;
    }
}

const char* assistShortName(int mode) {
    switch (mode) {
    case 1:
        return "N";
    case 2:
        return "S";
    case 3:
        return "OFF";
    default:
        return "D";
    }
}

// A chip that behaves like a dashboard lamp: dim while armed, bright amber and
// flashing while the system is actually working, quiet when it cannot be lit.
void drawAssistChip(const char* name, int mode, float x, float y, float w,
                    bool intervening = false) {
    const uint32_t accent = assistColour(mode);
    const bool lit =
        drivingoverhaul::assistLamp(drivingoverhaul::assistModeFromInt(mode),
                                    intervening) ==
        drivingoverhaul::AssistLamp::Active;
    const bool flash = lit && drivingoverhaul::lampFlashOn(GetTickCount64());

    drawRect(x, y, w, 0.018f, lit ? (flash ? 0x4A3410FF : 0x2A1E0AFF)
                                 : 0x1A1E24FF);
    drawRect(x, y, 0.0025f, 0.018f, lit ? 0xFFC24BFF : accent);
    drawText(name, x + 0.008f, y + 0.003f, 0.0075f,
             lit ? 0xFFC24BFF : 0x93A1B2FF, 0);
    drawText(assistShortName(mode), x + w - 0.008f, y + 0.003f, 0.0075f,
             lit ? 0xFFFFFFFF : accent, 2);
}

bool useMetricSpeed() {
    const int unit = g_speedUnit.load(std::memory_order_relaxed);
    if (unit == 1)
        return true;
    if (unit == 2)
        return false;
    return MISC::SHOULD_USE_METRIC_MEASUREMENTS() != 0;
}

// ViceHook 0.16+ drawing: real lines and polygons, so the gauge does not have
// to be approximated with axis-aligned rectangles. Resolved dynamically: an
// older loader simply has none and the gauge falls back to the circular style.
typedef void (*DrawLineFn)(float, float, float, float, float, std::uint32_t);
typedef void (*DrawPolyFn)(const float*, int, std::uint32_t);
typedef void (*DrawTextFontFn)(const char*, float, float, float, std::uint32_t,
                               int, int);

template <typename T>
T viceHookExport(const char* name) {
    HMODULE module = GetModuleHandleW(L"ViceHook.dll");
    if (module == nullptr)
        return nullptr;
    return reinterpret_cast<T>(GetProcAddress(module, name));
}

// Toast when the loader has it, log line when it does not, so a message never
// disappears silently. Statically importing showNotification would abort the
// load with Windows error 127 on any ViceHook that predates it.
void notify(const char* text) {
    using NotifyFn = void (*)(const char*);
    static NotifyFn fn = viceHookExport<NotifyFn>("showNotification");
    if (fn != nullptr)
        fn(text);
    else
        logLine(text);
}

DrawLineFn drawLineProc() {
    static DrawLineFn proc = viceHookExport<DrawLineFn>("drawLine");
    return proc;
}

DrawPolyFn drawPolyProc() {
    static DrawPolyFn proc = viceHookExport<DrawPolyFn>("drawPoly");
    return proc;
}

DrawTextFontFn drawTextFontProc() {
    static DrawTextFontFn proc = viceHookExport<DrawTextFontFn>("drawTextFont");
    return proc;
}

void drawStyledText(const char* text, float px, float py, float size,
                    std::uint32_t colour, int align, int font) {
    const DrawTextFontFn proc = drawTextFontProc();
    if (proc != nullptr)
        proc(text, px, py, size, colour, align, font);
    else
        drawText(text, px, py, size, colour, align);
}

// Compact variant of drawAssistChip for the gauge corner: same colours and
// labels, smaller box and text so two of them fit a narrower panel.
void drawTinyChip(const char* name, int mode, float x, float y, float w,
                  bool intervening = false) {
    const uint32_t accent = assistColour(mode);
    const bool lit =
        drivingoverhaul::assistLamp(drivingoverhaul::assistModeFromInt(mode),
                                    intervening) ==
        drivingoverhaul::AssistLamp::Active;
    const bool flash = lit && drivingoverhaul::lampFlashOn(GetTickCount64());

    drawRect(x, y, w, 0.013f, lit ? (flash ? 0x4A3410FF : 0x2A1E0AFF)
                                  : 0x1A1E24FF);
    drawRect(x, y, 0.002f, 0.013f, lit ? 0xFFC24BFF : accent);
    drawText(name, x + 0.005f, y + 0.0025f, 0.0055f,
             lit ? 0xFFC24BFF : 0x93A1B2FF, 0);
    drawText(assistShortName(mode), x + w - 0.005f, y + 0.0025f, 0.0055f,
             lit ? 0xFFFFFFFF : accent, 2);
}

// Needle gauge drawn with ViceHook's line and polygon calls (0.16+): a real
// annulus for the ring, real ticks, a real needle. On an older loader the calls
// are missing and the circular style stands in.
void drawGaugeHud() {
    const DrawLineFn line = drawLineProc();
    const DrawPolyFn poly = drawPolyProc();
    if (line == nullptr || poly == nullptr) {
        static bool loggedGauge = false;
        if (!loggedGauge) {
            loggedGauge = true;
            logLine(
                "Driving Overhaul: Gauge needs ViceHook 0.16+ (no line/polygon "
                "exports), nothing drawn");
        }
        return;
    }

    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    // A parked car with the engine off can leave the gear fields unavailable.
    // That is no reason to hide the whole dial: the needles still work, only the
    // gear letter is unknown.
    const bool gearKnown = engaged >= 0 && first >= 0;

    const float rpm = clampValue(
        g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
    const float speedMs = g_telemetrySpeed.load(std::memory_order_relaxed);
    const bool metric = useMetricSpeed();
    const float speed = metric ? speedMs * 3.6f : speedMs * 2.23694f;

    const uint32_t accent = mode == kModeManual
                                ? 0x00B4FFFF
                                : (mode == kModeSport ? 0xFF8A00FF : 0xAFC0D6FF);
    const char* modeName = mode == kModeManual
                               ? "MANUAL"
                               : (mode == kModeSport ? "SPORT" : "NORMAL");

    const float x = 0.812f;
    const float y = 0.664f;
    const float w = 0.158f;
    const float h = 0.236f;

    drawRect(x - 0.004f, y - 0.004f, w + 0.008f, h + 0.008f, 0x000000B0);
    drawRect(x - 0.002f, y - 0.002f, w + 0.004f, h + 0.004f, 0x2B2E33FF);
    drawRect(x, y, w, h, 0x0B0D10F2);
    drawRect(x, y, w, 0.003f, accent);
    drawStyledText(modeName, x + 0.007f, y + 0.004f, 0.008f, accent, 0, 2);

    constexpr float kAspect = 1.7778f;
    constexpr float kPi = 3.1415926535f;
    constexpr float kStart = 140.0f;
    constexpr float kSweep = 260.0f;

    const float cx = x + w * 0.5f;
    const float cy = y + 0.092f;
    const float ry = 0.076f;
    const float rx = ry / kAspect;

    auto angleAt = [&](float t) { return (kStart + t * kSweep) * kPi / 180.0f; };
    auto px = [&](float a, float s) { return cx + std::cos(a) * rx * s; };
    auto py = [&](float a, float s) { return cy + std::sin(a) * ry * s; };

    // A ring segment as one quad: outer edge forward, inner edge back.
    auto arc = [&](float a0, float a1, float inner, float outer,
                   uint32_t colour) {
        const float points[8] = {px(a0, outer), py(a0, outer), px(a1, outer),
                                 py(a1, outer), px(a1, inner), py(a1, inner),
                                 px(a0, inner), py(a0, inner)};
        poly(points, 4, colour);
    };
    auto disc = [&](float dx, float dy, float radius, uint32_t colour) {
        float points[48];
        const int n = 20;
        for (int i = 0; i < n; ++i) {
            const float a = 2.0f * kPi * static_cast<float>(i) /
                            static_cast<float>(n);
            points[i * 2] = dx + std::cos(a) * radius;
            points[i * 2 + 1] = dy + std::sin(a) * radius * kAspect;
        }
        poly(points, n, colour);
    };

    // Bezel, then the track, then the lit part on top of it.
    const int segments = 72;
    for (int i = 0; i < segments; ++i) {
        const float a0 = angleAt(static_cast<float>(i) / segments);
        const float a1 = angleAt(static_cast<float>(i + 1) / segments);
        arc(a0, a1, 0.82f, 1.02f, 0x333B45FF);
    }
    for (int i = 0; i < segments; ++i) {
        const float t0 = static_cast<float>(i) / segments;
        const float t1 = static_cast<float>(i + 1) / segments;
        const float a0 = angleAt(t0);
        const float a1 = angleAt(t1);

        uint32_t colour = 0x22282FFF;
        if (t1 > 0.88f)
            colour = 0x551A20FF;
        if (t0 <= rpm) {
            colour = 0x32D74BFF;
            if (t1 > 0.88f)
                colour = 0xFF2A2AFF;
            else if (t1 > 0.75f)
                colour = 0xFF8C00FF;
        }
        arc(a0, a1, 0.88f, 1.0f, colour);
    }

    // Minor ticks at every sixteenth, major ones every eighth.
    for (int i = 0; i <= 16; ++i) {
        const float t = static_cast<float>(i) / 16.0f;
        const float a = angleAt(t);
        const bool major = i % 2 == 0;
        const bool red = t > 0.88f;
        const float reach = major ? 1.10f : 1.05f;
        line(px(a, 1.01f), py(a, 1.01f), px(a, reach), py(a, reach),
             major ? 0.0026f : 0.0018f,
             red ? 0xFF6B6BFF : (major ? 0x9AA5B2FF : 0x5A646FFF));
    }

    // Numbers sit inside the ring, as on a modern digital tacho: outside them
    // there is no vertical room in a panel this size.
    char label[4] = {};
    for (int i = 0; i <= 8; i += 2) {
        const float a = angleAt(static_cast<float>(i) / 8.0f);
        std::snprintf(label, sizeof(label), "%d", i);
        drawStyledText(label, px(a, 0.70f), py(a, 0.70f) - 0.005f, 0.0100f,
                       i >= 8 ? 0xFF6B6BFF : 0x93A1B2FF, 1, 2);
    }

    // Needle: one line with a short tail, then the hub on top of it.
    const float needle = angleAt(rpm);
    line(px(needle, -0.06f), py(needle, -0.06f), px(needle, 0.93f),
         py(needle, 0.93f), 0.0046f, 0xFFF4EAFF);
    disc(cx, cy, 0.0110f, 0x15181DFF);
    disc(cx, cy, 0.0072f, 0x333B45FF);
    disc(cx, cy, 0.0034f, accent);

    char gearText[8] = {};
    if (!gearKnown)
        std::snprintf(gearText, sizeof(gearText), "--");
    else if (engaged < first)
        std::snprintf(gearText, sizeof(gearText), "R");
    else
        std::snprintf(gearText, sizeof(gearText), "%d", engaged - first + 1);

    drawStyledText(gearText, cx, y + 0.170f, 0.026f, 0xFFFFFFFF, 1, 2);

    char speedText[16] = {};
    std::snprintf(speedText, sizeof(speedText), "%.0f", speed);
    drawStyledText(speedText, cx, y + 0.198f, 0.0115f, 0xF2F6FFFF, 1, 3);
    drawStyledText(metric ? "KM/H" : "MPH", cx, y + 0.210f, 0.0060f,
                   0x93A1B2FF, 1, 3);

    drawTinyChip("TC", g_tcMode.load(std::memory_order_relaxed), x + 0.006f,
                 y + h - 0.021f, 0.034f,
                 g_tcCutting.load(std::memory_order_relaxed));
    drawTinyChip("SC", g_scMode.load(std::memory_order_relaxed),
                 x + w - 0.040f, y + h - 0.021f, 0.034f,
                 g_scCutting.load(std::memory_order_relaxed));

    const int launchState = g_launchState.load(std::memory_order_relaxed);
    if (launchState == static_cast<int>(drivingoverhaul::LaunchState::Armed) ||
        launchState == static_cast<int>(drivingoverhaul::LaunchState::Holding) ||
        launchState == static_cast<int>(drivingoverhaul::LaunchState::Launched)) {
        drawStyledText("LC", cx, y + h - 0.0195f, 0.0062f,
                           launchState == static_cast<int>(
                                               drivingoverhaul::LaunchState::Launched)
                               ? 0x32D74BFF
                               : 0xFF8C00FF,
                           1, 3);
    }
}

// The picture dial: artwork supplies the scale, ticks and numbers, so the plugin
// only blits it once a frame and draws the needle over the printed 0-300 km/h
// sweep, with the digits in the artwork's own LCD window. A missing file falls
// back to the drawn gauge instead of an empty panel.
int cachedTexture(int slot, const char* path) {
    static int cached[6] = {-2, -2, -2, -2, -2, -2};
    static char cachedPath[6][260] = {};
    if (slot < 0 || slot > 5)
        return -1;

    if (cached[slot] != -2 && std::strcmp(cachedPath[slot], path) == 0)
        return cached[slot];

    std::snprintf(cachedPath[slot], sizeof(cachedPath[slot]), "%s", path);
    cached[slot] = createTexture(path);
    // The API returns -1 for a missing file; 0 is a valid texture id.
    if (cached[slot] < 0) {
        char message[320] = {};
        std::snprintf(message, sizeof(message),
                      "Driving Overhaul: image %s not found next to "
                      "ViceHook.dll, that HUD style falls back to the drawn "
                      "gauge",
                      path);
        logLine(message);
    }
    return cached[slot];
}

int dialTexture() { return cachedTexture(0, g_dialImagePath); }

int clusterTexture() { return cachedTexture(1, g_clusterImagePath); }

int tachoTexture() { return cachedTexture(2, g_tachoImagePath); }

int amgTexture() { return cachedTexture(3, g_amgImagePath); }

int amg2Texture() { return cachedTexture(4, g_amg2ImagePath); }

struct HudAnchor {
    float x;
    float y;
};

// Corner placement for a picture HUD: 0 bottom right, 1 bottom left, 2 top
// right, 3 top left. Margins keep the artwork clear of the screen edge.
HudAnchor hudAnchor(int corner, float boxW, float boxH) {
    constexpr float marginX = 0.014f;
    constexpr float marginY = 0.022f;
    const bool rightSide = corner == 0 || corner == 2;
    const bool bottomSide = corner == 0 || corner == 1;
    HudAnchor anchor{};
    anchor.x = rightSide ? (0.995f - marginX - boxW) : marginX;
    anchor.y = bottomSide ? (0.995f - marginY - boxH) : marginY;
    return anchor;
}

// Orange needle with a soft glow and a short tail, the way the reference dial
// draws it: a rod of near-constant width that tapers only at the tip, over a
// dim wider pass that reads as glow. Keeping one implementation means the three
// picture styles cannot drift into three different needles.
void drawNeedlePoly(const DrawPolyFn poly, float hubX, float hubY, float radius,
                    float angle, float halfWidth) {
    constexpr float kAspect = drivingoverhaul::kDialAspect;
    const float ca = std::cos(angle);
    const float sa = std::sin(angle);

    auto at = [&](float along, float side, float& px, float& py) {
        const float ox = -sa * halfWidth * side;
        const float oy = ca * halfWidth * side * kAspect;
        px = hubX + ca * radius * along + ox;
        py = hubY + sa * radius * along * kAspect + oy;
    };

    // Blade: wide at the hub, tapering to a point at the tip, the way the
    // reference instrument needle is cut. Drawn twice, the wider dimmer copy
    // first so the edge reads as a glow.
    auto blade = [&](float widen, uint32_t colour) {
        float points[6] = {};
        at(0.02f, -1.00f * widen, points[0], points[1]);
        at(1.00f, 0.0f, points[2], points[3]);
        at(0.02f, 1.00f * widen, points[4], points[5]);
        poly(points, 3, colour);
    };
    blade(1.55f, 0x8C240066);  // glow
    blade(1.00f, 0xFF4A10FF);  // blade

    // Counterweight tail behind the pivot, part of the same painted assembly.
    float tail[8] = {};
    at(-0.22f, -0.30f, tail[0], tail[1]);
    at(0.06f, -0.38f, tail[2], tail[3]);
    at(0.06f, 0.38f, tail[4], tail[5]);
    at(-0.22f, 0.30f, tail[6], tail[7]);
    poly(tail, 4, 0x0E1014FF);
}

// Cap over the pivot, drawn to the artwork's own cap size: chrome rim, black
// disc, small boss. It covers the printed cap, so a pixel or two of error in the
// hub fraction can never show as an off-centre needle.
void drawNeedleHub(const DrawPolyFn poly, float cx, float cy, float radiusX) {
    auto disc = [&](float radius, uint32_t colour) {
        float points[40] = {};
        for (int i = 0; i < 20; ++i) {
            const float a = 2.0f * drivingoverhaul::kPi *
                            static_cast<float>(i) / 20.0f;
            points[i * 2] = cx + std::cos(a) * radius;
            points[i * 2 + 1] =
                cy + std::sin(a) * radius * drivingoverhaul::kDialAspect;
        }
        poly(points, 20, colour);
    };
    // Black instrument cap with a raised face and a centre pin, like the
    // reference needle: the rim is only slightly lighter than the body.
    disc(radiusX, 0x0E1014FF);
    disc(radiusX * 0.86f, 0x1B1F25FF);
    disc(radiusX * 0.62f, 0x23282FFF);
    disc(radiusX * 0.07f, 0x424A54FF);
}

// One line per style entry: the texture id it resolved and the values the layout
// depends on. When a picture HUD does not appear, this says which of them was
// empty instead of leaving it to guesswork.
void logStyleState(const char* style, int texture, int engaged, int first,
                   float speedMs, float rpm) {
    char line[200] = {};
    std::snprintf(line, sizeof(line),
                  "%s: texture=%d gear=%d first=%d speed=%.1f rpm=%.2f", style,
                  texture, engaged, first, speedMs * 2.23694f, rpm);
    logLine(line);
}

// The needle every picture style draws, with its width and cap derived from the
// radius rather than passed per call site: that is what keeps Cluster looking
// like Twin instead of merely similar.
// Paints a slice of a dial's printed ring, for the fuel bar the AMG artwork
// prints along its lower-left bezel. Angles are degrees clockwise from twelve,
// `radius`/`thickness` are x-fractions of the window like the needle's.
void drawArcFill(const DrawPolyFn poly, float cx, float cy, float radius,
                 float thickness, float fromDeg, float toDeg, uint32_t colour) {
    constexpr float kAspect = drivingoverhaul::kDialAspect;
    constexpr int kSteps = 24;
    const float span = toDeg - fromDeg;
    if (poly == nullptr || std::fabs(span) < 0.5f)
        return;

    auto at = [&](float deg, float r, float& px, float& py) {
        const float angle = (deg - 90.0f) * 0.017453292f;
        px = cx + std::cos(angle) * r;
        py = cy + std::sin(angle) * r * kAspect;
    };

    for (int i = 0; i < kSteps; ++i) {
        const float t0 = fromDeg + span * (static_cast<float>(i) / kSteps);
        const float t1 = fromDeg + span * (static_cast<float>(i + 1) / kSteps);
        float points[8] = {};
        at(t0, radius + thickness * 0.5f, points[0], points[1]);
        at(t1, radius + thickness * 0.5f, points[2], points[3]);
        at(t1, radius - thickness * 0.5f, points[4], points[5]);
        at(t0, radius - thickness * 0.5f, points[6], points[7]);
        poly(points, 4, colour);
    }
}

void drawGaugeNeedle(const DrawPolyFn poly, float hubX, float hubY, float radius,
                     float angle, float capRadius) {
    drawNeedlePoly(poly, hubX, hubY, radius, angle, radius * 0.055f);
    drawNeedleHub(poly, hubX, hubY, capRadius);
}

void drawImageGauge() {
    const DrawLineFn line = drawLineProc();
    const DrawPolyFn poly = drawPolyProc();
    const int texture = dialTexture();
    if (texture < 0 || line == nullptr || poly == nullptr) {
        // Never draw another style's layout in this one: a missing picture is
        // an empty overlay, not the drawn gauge.
        static bool loggedImage = false;
        if (!loggedImage) {
            loggedImage = true;
            logLine("Driving Overhaul: Image style has no texture, nothing drawn");
        }
        return;
    }

    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    // A parked car with the engine off can leave the gear fields unavailable.
    // That is no reason to hide the whole dial: the needles still work, only the
    // gear letter is unknown.
    const bool gearKnown = engaged >= 0 && first >= 0;

    static bool loggedImageState = false;
    if (!loggedImageState) {
        loggedImageState = true;
        logStyleState("Image", texture, engaged, first,
                      g_telemetrySpeed.load(std::memory_order_relaxed),
                      g_telemetryRpm.load(std::memory_order_relaxed));
    }

    // The needle is the speedometer here, so no digits repeat it in the LCD.
    const float speedMs = g_telemetrySpeed.load(std::memory_order_relaxed);
    const float kmh = speedMs * 3.6f;

    constexpr float kAspect = drivingoverhaul::kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
    const float w = 0.150f * scale;
    const float hImg = w * kAspect;  // same width in pixels once y is corrected
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), w, hImg);
    const float x = anchor.x;
    const float y = anchor.y;
    // No backing panel: the artwork has its own face and bezel, and a dark
    // rectangle behind a round dial reads as a box glued to the screen.
    drawImage(texture, x, y, w, hImg, 1.0f);

    // Needle, in the artwork's own coordinates: hub measured from the printed cap,
    // reaching just past the printed inner labels.
    const Placement& needlePlace = g_devOffset[kSlotNeedle1][kStyleImage];
    const float hubX = x + w * 0.49740f + needlePlace.x;
    const float hubY = y + hImg * 0.49089f + needlePlace.y;
    const float radius = w * 0.360f * needlePlace.size;
    const float angle = drivingoverhaul::dialNeedleAngle(kmh);

    drawGaugeNeedle(poly, hubX, hubY, radius, angle, w * 0.0600f);

    // Read like a real BMW cluster: D in normal, S in sport, and the gear number
    // in front of an M when you are shifting yourself.
    char gearText[8] = {};
    if (!gearKnown)
        std::snprintf(gearText, sizeof(gearText), "--");
    else if (mode == kModeManual) {
        if (engaged < first)
            std::snprintf(gearText, sizeof(gearText), "MR");
        else
            std::snprintf(gearText, sizeof(gearText), "M%d",
                          engaged - first + 1);
    } else if (mode == kModeSport) {
        std::snprintf(gearText, sizeof(gearText), "S");
    } else {
        std::snprintf(gearText, sizeof(gearText), "D");
    }
    const float lcdY = y + hImg * 0.760f;
    drawStyledText(gearText, x + w * 0.375f, lcdY, 0.0135f, 0xFFC078FF, 1, 3);

    // The LCD is otherwise empty, so a TC or SC there is the closest thing this
    // dial has to a warning light: it appears while that assist is cutting and
    // blinks with the lamp, and stays put as "TC OFF" when the player turned the
    // assist off, which is the one state worth knowing at a glance.
    const unsigned long long nowMs = GetTickCount64();
    auto lcdLamp = [&](const char* name, int assistMode, bool cutting,
                       float atX) {
        const drivingoverhaul::AssistMode modeValue =
            drivingoverhaul::assistModeFromInt(assistMode);
        const Placement& lamp = lampOffsetFor(name, kStyleImage);
        if (modeValue == drivingoverhaul::AssistMode::Off) {
            char label[12] = {};
            std::snprintf(label, sizeof(label), "%s OFF", name);
            drawStyledText(label, x + w * atX + lamp.x, lcdY + 0.0022f + lamp.y,
                           0.0058f * lamp.size, 0x9A4A4AFF, 1, 3);
            return;
        }
        const bool lit = drivingoverhaul::assistLamp(modeValue, cutting) ==
                         drivingoverhaul::AssistLamp::Active;
        if (!lit)
            return;
        const bool flash = drivingoverhaul::lampFlashOn(nowMs);
        drawStyledText(name, x + w * atX + lamp.x, lcdY + 0.0015f + lamp.y,
                       0.0072f * lamp.size, flash ? 0xFFC24BFF : 0x7A5620FF, 1,
                       3);
    };
    lcdLamp("TC", g_tcMode.load(std::memory_order_relaxed),
            g_tcCutting.load(std::memory_order_relaxed), 0.545f);
    lcdLamp("SC", g_scMode.load(std::memory_order_relaxed),
            g_scCutting.load(std::memory_order_relaxed), 0.655f);

    // Drive mode sits in the gap between the ends of the printed scale, above the
    // LCD. The assists are warning lights in the LCD instead of a second copy of
    // their state here.
    // The drive mode is in the gear field now (D / S / M1), so nothing repeats it
    // above the LCD.

    const int launchState = g_launchState.load(std::memory_order_relaxed);
    if (launchState == static_cast<int>(drivingoverhaul::LaunchState::Armed) ||
        launchState == static_cast<int>(drivingoverhaul::LaunchState::Holding) ||
        launchState == static_cast<int>(drivingoverhaul::LaunchState::Launched)) {
        drawText("LC", x + w * 0.500f, y + hImg * 0.716f, 0.0078f,
                 launchState == static_cast<int>(
                                      drivingoverhaul::LaunchState::Launched)
                     ? 0x32D74BFF
                     : 0xFF8C00FF,
                 1);
    }
}

// Wide cluster artwork: two big dials, two small ones, the indicator arrows and
// the segment strip. One blit, then needles; a reading the game does not expose
// leaves its needle off instead of parking it at a made-up value.
void drawClusterHud() {
    const DrawLineFn line = drawLineProc();
    const DrawPolyFn poly = drawPolyProc();
    const int texture = clusterTexture();
    if (texture < 0 || line == nullptr || poly == nullptr) {
        static bool loggedCluster = false;
        if (!loggedCluster) {
            loggedCluster = true;
            logLine(
                "Driving Overhaul: Cluster style has no texture, nothing drawn");
        }
        return;
    }

    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    // A parked car with the engine off can leave the gear fields unavailable.
    // That is no reason to hide the whole dial: the needles still work, only the
    // gear letter is unknown.
    const bool gearKnown = engaged >= 0 && first >= 0;

    static bool loggedClusterState = false;
    if (!loggedClusterState) {
        loggedClusterState = true;
        logStyleState("Cluster", texture, engaged, first,
                      g_telemetrySpeed.load(std::memory_order_relaxed),
                      g_telemetryRpm.load(std::memory_order_relaxed));
    }

    constexpr float kImageAspect = 2.156f;  // 1024 x 475
    constexpr float kAspect = drivingoverhaul::kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
    const float w = 0.40f * scale;
    const float hImg = w * kAspect / kImageAspect;
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), w, hImg);
    const float x = anchor.x;
    const float y = anchor.y;
    drawImage(texture, x, y, w, hImg, 1.0f);

    // Needle, placed by fractions of the artwork so a recalibrated dial only
    // moves numbers. Shape and colour come from the shared helper.
    auto needle = [&](int slot, float hubFx, float hubFy, float lengthFrac,
                      float angle, float halfWidth, float hubFrac) {
        const Placement& place = g_devOffset[slot][kStyleCluster];
        const float hubX = x + w * hubFx + place.x;
        const float hubY = y + hImg * hubFy + place.y;
        (void)halfWidth;
        // hubFrac is the cap radius, sized to cover this artwork's printed hub
        // rather than the rail the needle pivots on.
        drawGaugeNeedle(poly, hubX, hubY, w * lengthFrac * place.size, angle,
                        w * hubFrac);
    };

    const unsigned long long nowMs = GetTickCount64();
    const float mph =
        g_telemetrySpeed.load(std::memory_order_relaxed) * 2.23694f;
    needle(kSlotNeedle1, 0.43360f, 0.38740f, 0.160f,
           drivingoverhaul::scaleAngle(drivingoverhaul::kClusterSpeed, mph),
           0.0016f, 0.0200f);

    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
    needle(kSlotNeedle2, 0.81930f, 0.38740f, 0.160f,
           drivingoverhaul::scaleAngle(drivingoverhaul::kClusterRpm,
                                       rpm * drivingoverhaul::kClusterRpmMax),
           0.0016f, 0.0200f);

    // Fuel gauge on the left. Coolant has no source on this build and this
    // artwork prints its temperature scale inside the tacho, so no needle there.
    const float fuel = g_fuelLevel.load(std::memory_order_relaxed);
    if (fuel >= 0.0f)
        needle(kSlotNeedle3, 0.11380f, 0.38740f, 0.095f,
               drivingoverhaul::scaleAngle(drivingoverhaul::kClusterFuel, fuel),
               0.0011f, 0.0120f);

    // Indicator arrows, blinking at the usual 1.6 Hz cadence while that signal
    // is on. This artwork has no printed arrows, so they go either side of the
    // segment strip.
    const bool blink = ((nowMs / 380ull) % 2ull) == 0ull;
    if (blink && g_indicatorLeft.load(std::memory_order_relaxed))
        drawStyledText("<", x + w * 0.108f, y + hImg * 0.845f, 0.016f,
                       0x2FFF6AFF, 1, 3);
    if (blink && g_indicatorRight.load(std::memory_order_relaxed))
        drawStyledText(">", x + w * 0.892f, y + hImg * 0.845f, 0.016f,
                       0x2FFF6AFF, 1, 3);

    char gearText[8] = {};
    if (!gearKnown)
        std::snprintf(gearText, sizeof(gearText), "--");
    else if (mode == kModeManual) {
        if (engaged < first)
            std::snprintf(gearText, sizeof(gearText), "MR");
        else
            std::snprintf(gearText, sizeof(gearText), "M%d", engaged - first + 1);
    } else if (mode == kModeSport) {
        std::snprintf(gearText, sizeof(gearText), "S");
    } else {
        std::snprintf(gearText, sizeof(gearText), "D");
    }
    drawStyledText(gearText, x + w * 0.225f, y + hImg * 0.885f, 0.011f,
                   0xFFC078FF, 1, 3);

    // Fuel percentage in the right block of the strip: the gauge has a needle,
    // this saves reading it at a glance.
    char fuelText[24] = {};
    if (fuel >= 0.0f)
        std::snprintf(fuelText, sizeof(fuelText), "%.0f%%", fuel * 100.0f);
    else
        std::snprintf(fuelText, sizeof(fuelText), "--");
    drawStyledText(fuelText, x + w * 0.780f, y + hImg * 0.885f, 0.011f,
                   0xFFC078FF, 1, 3);

    // Clock, in the strip's middle block under the assist lamps.
    {
        char clockText[16] = {};
        formatClock(clockText, sizeof(clockText));
        const Placement& place = g_devOffset[kSlotClock][kStyleCluster];
        drawStyledText(clockText, x + w * 0.450f + place.x,
                       y + hImg * 0.912f + place.y,
                       0.010f * place.size, 0xFFC078FF, 1, 3);
    }

    auto assistLabel = [&](const char* name, int assistMode, bool cutting,
                           float atX) {
        const drivingoverhaul::AssistMode value =
            drivingoverhaul::assistModeFromInt(assistMode);
        const Placement& lamp = lampOffsetFor(name, kStyleCluster);
        char label[12] = {};
        uint32_t colour = 0;
        if (value == drivingoverhaul::AssistMode::Off) {
            std::snprintf(label, sizeof(label), "%s OFF", name);
            colour = 0x9A4A4AFF;
        } else if (drivingoverhaul::assistLamp(value, cutting) ==
                   drivingoverhaul::AssistLamp::Active) {
            std::snprintf(label, sizeof(label), "%s", name);
            colour = ((nowMs / 90ull) % 2ull) == 0ull ? 0xFFC24BFF : 0x7A5620FF;
        } else {
            return;
        }
        // Same baseline as the gear and the fuel percentage: the middle block of
        // the strip sits at the same height as its two end blocks.
        drawStyledText(label, x + w * atX + lamp.x, y + hImg * 0.885f + lamp.y,
                       0.0075f * lamp.size, colour, 1, 3);
    };
    assistLabel("TC", g_tcMode.load(std::memory_order_relaxed),
                g_tcCutting.load(std::memory_order_relaxed), 0.420f);
    assistLabel("SC", g_scMode.load(std::memory_order_relaxed),
                g_scCutting.load(std::memory_order_relaxed), 0.520f);
}

// Twin style: the M5 speedometer and a single tacho side by side. The tacho's own
// LCD takes the fuel percentage, which the petrol native does report on this
// build even though no game field exposes it.
void drawTwinHud() {
    const DrawPolyFn poly = drawPolyProc();
    const int speedTexture = dialTexture();
    const int tachoTextureId = tachoTexture();
    if (poly == nullptr || speedTexture < 0 || tachoTextureId < 0) {
        static bool loggedTwin = false;
        if (!loggedTwin) {
            loggedTwin = true;
            char message[160] = {};
            std::snprintf(message, sizeof(message),
                          "Driving Overhaul: Twin missing textures (speed=%d "
                          "tacho=%d), nothing drawn",
                          speedTexture, tachoTextureId);
            logLine(message);
        }
        return;
    }

    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    // A parked car with the engine off can leave the gear fields unavailable.
    // That is no reason to hide the whole dial: the needles still work, only the
    // gear letter is unknown.
    const bool gearKnown = engaged >= 0 && first >= 0;

    constexpr float kAspect = drivingoverhaul::kDialAspect;
    const float scale = clampValue(g_twinScale.load(std::memory_order_relaxed),
                                  0.50f, 1.50f);
    const float dialW = 0.16f * scale;
    const float dialH = dialW * kAspect;
    const float gapX = 0.004f * scale;
    const float pairW = dialW * 2.0f + gapX;
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), pairW, dialH);
    const float leftX = anchor.x;
    const float y = anchor.y;
    const float rightX = leftX + dialW + gapX;

    drawImage(speedTexture, leftX, y, dialW, dialH, 1.0f);
    drawImage(tachoTextureId, rightX, y, dialW, dialH, 1.0f);

    auto needle = [&](int slot, float originX, float hubFx, float hubFy,
                      float lengthFrac, float angle, float halfWidth,
                      float hubFrac) {
        const Placement& place = g_devOffset[slot][kStyleTwin];
        const float hubX = originX + dialW * hubFx + place.x;
        const float hubY = y + dialH * hubFy + place.y;
        (void)halfWidth;
        (void)hubFrac;
        drawGaugeNeedle(poly, hubX, hubY, dialW * lengthFrac * place.size, angle,
                        dialW * 0.0600f);
    };

    const float kmh =
        g_telemetrySpeed.load(std::memory_order_relaxed) * 3.6f;
    needle(kSlotNeedle1, leftX, 0.49960f, 0.49520f, 0.360f,
           drivingoverhaul::dialNeedleAngle(kmh), 0.0022f, 0.0600f);

    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
    needle(kSlotNeedle2, rightX, 0.49960f, 0.49520f, 0.350f,
           drivingoverhaul::scaleAngle(drivingoverhaul::kClusterRpm,
                                       rpm * drivingoverhaul::kClusterRpmMax),
           0.0022f, 0.0620f);

    // Fuel in the tacho's LCD window. Unknown reads as two dashes rather than a
    // number nobody can trust.
    const float fuel = g_fuelLevel.load(std::memory_order_relaxed);
    char fuelText[24] = {};
    if (fuel >= 0.0f)
        std::snprintf(fuelText, sizeof(fuelText), "FUEL %.0f%%", fuel * 100.0f);
    else
        std::snprintf(fuelText, sizeof(fuelText), "FUEL --");
    drawStyledText(fuelText, rightX + dialW * 0.500f, y + dialH * 0.760f,
                   0.0135f * scale, fuel >= 0.0f ? 0xFFC078FF : 0x8A6A2EFF, 1,
                   3);

    // Clock on the tacho's LCD, one line under the fuel reading.
    {
        char clockText[16] = {};
        formatClock(clockText, sizeof(clockText));
        const Placement& place = g_devOffset[kSlotClock][kStyleTwin];
        drawStyledText(clockText, rightX + dialW * 0.500f + place.x,
                       y + dialH * 0.815f + place.y,
                       0.0135f * scale * place.size, 0xFFC078FF, 1, 3);
    }

    // The speedometer's LCD carries what the single Image style carries: the
    // drive mode and gear, then TC and SC, lit only while they are cutting and
    // reading "TC OFF" / "SC OFF" when switched off.
    const int mode = g_mode.load(std::memory_order_relaxed);
    char gearText[8] = {};
    if (!gearKnown)
        std::snprintf(gearText, sizeof(gearText), "--");
    else if (mode == kModeManual) {
        if (engaged < first)
            std::snprintf(gearText, sizeof(gearText), "MR");
        else
            std::snprintf(gearText, sizeof(gearText), "M%d", engaged - first + 1);
    } else if (mode == kModeSport) {
        std::snprintf(gearText, sizeof(gearText), "S");
    } else {
        std::snprintf(gearText, sizeof(gearText), "D");
    }
    const float lcdY = y + dialH * 0.760f;
    drawStyledText(gearText, leftX + dialW * 0.375f, lcdY, 0.0155f * scale,
                   0xFFC078FF, 1, 3);

    const unsigned long long nowMs = GetTickCount64();
    auto lcdLamp = [&](const char* name, int assistMode, bool cutting,
                       float atX) {
        const drivingoverhaul::AssistMode value =
            drivingoverhaul::assistModeFromInt(assistMode);
        const Placement& lamp = lampOffsetFor(name, kStyleTwin);
        char label[12] = {};
        uint32_t colour = 0;
        if (value == drivingoverhaul::AssistMode::Off) {
            std::snprintf(label, sizeof(label), "%s OFF", name);
            colour = 0x9A4A4AFF;
        } else if (drivingoverhaul::assistLamp(value, cutting) ==
                   drivingoverhaul::AssistLamp::Active) {
            std::snprintf(label, sizeof(label), "%s", name);
            colour = ((nowMs / 90ull) % 2ull) == 0ull ? 0xFFC24BFF : 0x7A5620FF;
        } else {
            return;
        }
        drawStyledText(label, leftX + dialW * atX + lamp.x,
                       lcdY + 0.0015f + lamp.y, 0.0072f * scale * lamp.size,
                       colour, 1, 3);
    };
    lcdLamp("TC", g_tcMode.load(std::memory_order_relaxed),
            g_tcCutting.load(std::memory_order_relaxed), 0.545f);
    lcdLamp("SC", g_scMode.load(std::memory_order_relaxed),
            g_scCutting.load(std::memory_order_relaxed), 0.655f);
}

// The AMG pair: one picture with a 330 km/h speedometer on the left and a 0-8
// tacho on the right, both sweeping 228 to 488 degrees. The artwork carries its
// own fuel and temperature arcs but no hub, so the needles are the only thing
// drawn on top.
void drawAmgHud() {
    const DrawLineFn line = drawLineProc();
    const DrawPolyFn poly = drawPolyProc();
    const int texture = amgTexture();
    if (texture < 0 || line == nullptr || poly == nullptr) {
        static bool loggedAmg = false;
        if (!loggedAmg) {
            loggedAmg = true;
            logLine("Driving Overhaul: AMG style has no texture, nothing drawn");
        }
        return;
    }

    constexpr float kImageAspect = 2.0941f;  // 1024 x 489
    constexpr float kAspect = drivingoverhaul::kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
    const float w = 0.40f * scale;
    const float hImg = w * kAspect / kImageAspect;
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), w, hImg);
    drawImage(texture, anchor.x, anchor.y, w, hImg, 1.0f);

    const float kmh =
        g_telemetrySpeed.load(std::memory_order_relaxed) * 3.6f;
    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);

    // Both dials share one centre height and one radius in the artwork, so only
    // the horizontal centre and the scale differ between them.
    // The artwork prints a 0-1 fuel bar along the speedo's lower-left bezel;
    // fill it from the live level before the needles go over it.
    const float fuelLevel = g_fuelLevel.load(std::memory_order_relaxed);
    if (fuelLevel >= 0.0f) {
        const float level = clampValue(fuelLevel, 0.0f, 1.0f);
        const Placement& bar = g_devOffset[kSlotFuel][kStyleAmg];
        const float start = 207.1f + bar.rot;
        drawArcFill(poly, anchor.x + w * 0.2383f + bar.x,
                    anchor.y + hImg * 0.4990f + bar.y, w * 0.205f * bar.size,
                    w * 0.013f, start, start + (152.0f - 207.1f) * level,
                    level < 0.15f ? 0xFF3B30FF : 0xFFC078FF);
    }

    auto needle = [&](int slot, float hubFx, float angle) {
        const Placement& place = g_devOffset[slot][kStyleAmg];
        drawGaugeNeedle(poly, anchor.x + w * hubFx + place.x,
                        anchor.y + hImg * 0.4990f + place.y,
                        w * 0.195f * place.size, angle, w * 0.020f);
    };
    needle(kSlotNeedle1, 0.2383f,
           drivingoverhaul::scaleAngle(drivingoverhaul::kAmgSpeed, kmh));
    needle(kSlotNeedle2, 0.7607f,
           drivingoverhaul::scaleAngle(drivingoverhaul::kAmgRpm,
                                       rpm * drivingoverhaul::kAmgRpmMax));

    // The artwork has no LCD, so the gear field every other picture style shows
    // (D / S / M1 — the drive mode and the gear in one readout) is drawn inside
    // the tacho face, under the hub where the needle sweeps but cannot hide it.
    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    char gearText[8] = {};
    if (engaged < 0 || first < 0)
        std::snprintf(gearText, sizeof(gearText), "--");
    else if (mode == kModeManual) {
        if (engaged < first)
            std::snprintf(gearText, sizeof(gearText), "MR");
        else
            std::snprintf(gearText, sizeof(gearText), "M%d", engaged - first + 1);
    } else if (mode == kModeSport) {
        std::snprintf(gearText, sizeof(gearText), "S");
    } else {
        std::snprintf(gearText, sizeof(gearText), "D");
    }
    const Placement& gearSlot = g_devOffset[kSlotGear][kStyleAmg];
    drawStyledText(gearText, anchor.x + w * 0.7607f + gearSlot.x,
                   anchor.y + hImg * 0.6000f + gearSlot.y,
                   0.028f * scale * gearSlot.size, 0xFFC078FF, 1, 3);
}

// The AMG2 cluster: the same two dials as AMG, but this artwork prints a gear
// selector (R/N/S/P/D) inside the speedo and leaves a screen between the dials.
// The selector letter for the current state is ringed in amber, the manual gear
// number and the TC/SC warning lights go on that screen.
void drawAmg2Hud() {
    const DrawPolyFn poly = drawPolyProc();
    const int texture = amg2Texture();
    if (texture < 0 || poly == nullptr) {
        static bool loggedAmg2 = false;
        if (!loggedAmg2) {
            loggedAmg2 = true;
            logLine("Driving Overhaul: AMG2 style has no texture, nothing drawn");
        }
        return;
    }

    constexpr float kImageAspect = 2.6877f;  // 1024 x 381
    constexpr float kAspect = drivingoverhaul::kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
    const float w = 0.40f * scale;
    const float hImg = w * kAspect / kImageAspect;
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), w, hImg);
    drawImage(texture, anchor.x, anchor.y, w, hImg, 1.0f);

    const float kmh =
        g_telemetrySpeed.load(std::memory_order_relaxed) * 3.6f;
    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);

    // Both dials print a small hub ring, so the needle goes on bare: a drawn cap
    // would sit a few pixels off the printed one and read as a wobbly pivot.
    // Fuel bar on the lower-left bezel, filled from the live level; the needles
    // are drawn after so a needle crossing it stays readable.
    const float fuelLevel = g_fuelLevel.load(std::memory_order_relaxed);
    if (fuelLevel >= 0.0f) {
        const float level = clampValue(fuelLevel, 0.0f, 1.0f);
        const Placement& bar = g_devOffset[kSlotFuel][kStyleAmg2];
        const float start = 197.0f + bar.rot;
        drawArcFill(poly, anchor.x + w * 0.1956f + bar.x,
                    anchor.y + hImg * 0.4614f + bar.y, w * 0.170f * bar.size,
                    w * 0.011f, start, start + (148.0f - 197.0f) * level,
                    level < 0.15f ? 0xFF3B30FF : 0xFFC078FF);
    }

    auto needle = [&](int slot, float hubFx, float hubFy, float angle) {
        const Placement& place = g_devOffset[slot][kStyleAmg2];
        const float radius = w * 0.142f * place.size;
        drawNeedlePoly(poly, anchor.x + w * hubFx + place.x,
                       anchor.y + hImg * hubFy + place.y, radius, angle,
                       radius * 0.055f);
    };
    needle(kSlotNeedle1, 0.1956f, 0.4614f,
           drivingoverhaul::scaleAngle(drivingoverhaul::kAmg2Speed, kmh));
    needle(kSlotNeedle2, 0.8233f, 0.5155f,
           drivingoverhaul::scaleAngle(drivingoverhaul::kAmg2Rpm,
                                       rpm * drivingoverhaul::kAmgRpmMax));

    // The printed selector, measured off the artwork: R at the top of the cross,
    // D at the bottom, S and P either side of N.
    struct SelectorGlyph {
        const char* name;
        float x;  // artwork fractions
        float y;
    };
    static const SelectorGlyph kSelector[] = {{"R", 0.192f, 0.610f},
                                              {"N", 0.193f, 0.678f},
                                              {"S", 0.151f, 0.679f},
                                              {"P", 0.217f, 0.674f},
                                              {"D", 0.192f, 0.744f}};

    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    const bool gearKnown = engaged >= 0 && first >= 0;

    int highlight = 4;  // D
    if (gearKnown && engaged < first)
        highlight = 0;  // R
    else if (mode == kModeSport)
        highlight = 2;  // S
    else if (mode == kModeManual)
        highlight = -1;  // manual has no printed letter; the screen shows M<n>

    if (highlight >= 0) {
        const SelectorGlyph& glyph = kSelector[highlight];
        const float cx = anchor.x + w * glyph.x;
        const float cy = anchor.y + hImg * glyph.y;
        const float halfW = w * 0.0135f;
        const float halfH = hImg * 0.0250f;
        const float edgeX = w * 0.0018f;
        const float edgeY = hImg * 0.0040f;
        const uint32_t amber = 0xFFC24BFF;
        drawRect(cx - halfW, cy - halfH, halfW * 2.0f, edgeY, amber);
        drawRect(cx - halfW, cy + halfH - edgeY, halfW * 2.0f, edgeY, amber);
        drawRect(cx - halfW, cy - halfH, edgeX, halfH * 2.0f, amber);
        drawRect(cx + halfW - edgeX, cy - halfH, edgeX, halfH * 2.0f, amber);
    }

    // Manual gear sits above the lamps on the centre screen; Normal and Sport
    // already say it with the ringed selector letter.
    if (mode == kModeManual && gearKnown) {
        char gearText[8] = {};
        if (engaged < first)
            std::snprintf(gearText, sizeof(gearText), "MR");
        else
            std::snprintf(gearText, sizeof(gearText), "M%d", engaged - first + 1);
        const Placement& gear = g_devOffset[kSlotGear][kStyleAmg2];
        drawStyledText(gearText, anchor.x + w * 0.500f + gear.x,
                       anchor.y + hImg * 0.355f + gear.y,
                       0.0130f * scale * gear.size, 0xFFC24BFF, 1, 3);
    }

    // The screen's rows, laid out like the reference instrument and kept clear of
    // the seam that runs across the artwork at ~0.13: lamps and the clock on top,
    // the digital speed (with its unit beside it) in the middle, gear and the
    // brake light on the bottom row.
    {
        char clockText[16] = {};
        formatClock(clockText, sizeof(clockText));
        const Placement& place = g_devOffset[kSlotClock][kStyleAmg2];
        drawStyledText(clockText, anchor.x + w * 0.610f + place.x,
                       anchor.y + hImg * 0.150f + place.y,
                       0.0105f * scale * place.size, 0xE8ECF1FF, 2, 3);
    }

    // Digital speed, the big number the reference screen puts in the middle. The
    // unit sits beside the digits rather than under them, which is both what the
    // reference does and what keeps the row inside the screen band.
    {
        char speedText[16] = {};
        std::snprintf(speedText, sizeof(speedText), "%.0f",
                      g_telemetrySpeed.load(std::memory_order_relaxed) *
                          3.6f);
        const Placement& place = g_devOffset[kSlotSpeed][kStyleAmg2];
        drawStyledText(speedText, anchor.x + w * 0.505f + place.x,
                       anchor.y + hImg * 0.175f + place.y,
                       0.032f * scale * place.size, 0xFFFFFFFF, 2, 3);
        drawStyledText("km/h", anchor.x + w * 0.512f + place.x,
                       anchor.y + hImg * 0.196f + place.y,
                       0.0095f * scale * place.size, 0x93A1B2FF, 0, 3);
    }

    // Parking brake lamp: the game exposes no indicator or headlight getter on
    // this build, but the handbrake input is readable, and that is the light the
    // reference screen shows on the right.
    {
        const bool brakeOn = g_handbrakeOn.load(std::memory_order_relaxed);
        const Placement& place = g_devOffset[kSlotBrake][kStyleAmg2];
        drawStyledText("P", anchor.x + w * 0.610f + place.x,
                       anchor.y + hImg * 0.355f + place.y,
                       0.0130f * scale * place.size,
                       brakeOn ? 0xFF3B30FF : 0x7A3430FF, 2, 3);
    }

    const unsigned long long nowMs = GetTickCount64();
    auto screenLamp = [&](const char* name, int assistMode, bool cutting,
                          float atX) {
        const drivingoverhaul::AssistMode value =
            drivingoverhaul::assistModeFromInt(assistMode);
        char label[12] = {};
        uint32_t colour = 0;
        if (value == drivingoverhaul::AssistMode::Off) {
            std::snprintf(label, sizeof(label), "%s OFF", name);
            colour = 0xD0534AFF;
        } else if (drivingoverhaul::assistLamp(value, cutting) ==
                   drivingoverhaul::AssistLamp::Active) {
            std::snprintf(label, sizeof(label), "%s", name);
            colour = ((nowMs / 90ull) % 2ull) == 0ull ? 0xFFC24BFF : 0x7A5620FF;
        } else {
            return;
        }
        const Placement& offset = lampOffsetFor(name, kStyleAmg2);
        drawStyledText(label, anchor.x + w * atX + offset.x,
                       anchor.y + hImg * 0.150f + offset.y,
                       0.0112f * scale * offset.size, colour, 1, 3);
    };
    screenLamp("TC", g_tcMode.load(std::memory_order_relaxed),
               g_tcCutting.load(std::memory_order_relaxed), 0.408f);
    screenLamp("SC", g_scMode.load(std::memory_order_relaxed),
               g_scCutting.load(std::memory_order_relaxed), 0.468f);
}

void drawHud() {
    if (!g_showHud.load(std::memory_order_relaxed) ||
        !g_inVehicle.load(std::memory_order_relaxed))
        return;

    const int hudStyle = g_hudStyle.load(std::memory_order_relaxed);
    static int loggedStyle = -1;
    if (hudStyle != loggedStyle) {
        loggedStyle = hudStyle;
        char styleLine[900] = {};
        std::snprintf(styleLine, sizeof(styleLine),
                      "hud style -> %d (files: %s | %s | %s | %s | %s)", hudStyle,
                      g_dialImagePath, g_clusterImagePath, g_tachoImagePath,
                      g_amgImagePath, g_amg2ImagePath);
        logLine(styleLine);
    }
    if (hudStyle == 7) {
        drawAmg2Hud();
        return;
    }
    if (hudStyle == 6) {
        drawAmgHud();
        return;
    }
    if (hudStyle == 5) {
        drawTwinHud();
        return;
    }
    if (hudStyle == 4) {
        drawClusterHud();
        return;
    }
    if (hudStyle == 3) {
        drawImageGauge();
        return;
    }
    if (hudStyle == 2) {
        drawGaugeHud();
        return;
    }

    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    // A parked car with the engine off can leave the gear fields unavailable.
    // That is no reason to hide the whole dial: the needles still work, only the
    // gear letter is unknown.
    const bool gearKnown = engaged >= 0 && first >= 0;

    const float rpm = clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
    const float throttle = clampValue(
        g_telemetryThrottle.load(std::memory_order_relaxed), 0.0f, 1.0f);
    const float speedMs = g_telemetrySpeed.load(std::memory_order_relaxed);
    const bool metric = useMetricSpeed();
    const float speed = metric ? speedMs * 3.6f : speedMs * 2.23694f;

    static uint64_t flashUntil = 0;
    static bool wasAtLimit = false;
    const uint64_t now = GetTickCount64();
    const bool atLimit = rpm >= 0.95f;
    if (atLimit && !wasAtLimit)
        flashUntil = now + 500;
    wasAtLimit = atLimit;

    const bool flashOn = now < flashUntil && ((now / 70) % 2 == 0);
    const bool flashing = now < flashUntil;

    const uint32_t accent = mode == kModeManual
                                ? 0x00B4FFFF
                                : (mode == kModeSport ? 0xFF8A00FF : 0xAFC0D6FF);
    const char* modeName = mode == kModeManual
                               ? "MANUAL"
                               : (mode == kModeSport ? "SPORT" : "NORMAL");

    const float x = 0.750f;
    const float y = 0.720f;
    const float w = 0.235f;
    const float h = 0.170f;

    drawRect(x - 0.004f, y - 0.004f, w + 0.008f, h + 0.008f, 0x000000B0);
    drawRect(x - 0.002f, y - 0.002f, w + 0.004f, h + 0.004f, 0x2B2E33FF);
    drawRect(x, y, w, h, 0x0B0D10F2);
    drawRect(x, y, w, 0.003f, accent);

    drawText(modeName, x + 0.014f, y + 0.010f, 0.012f, accent, 0);
    const int launchState = g_launchState.load(std::memory_order_relaxed);
    drawAssistChip(
        "LC",
        launchState == static_cast<int>(drivingoverhaul::LaunchState::Holding) ||
                launchState == static_cast<int>(drivingoverhaul::LaunchState::Launched)
            ? 2
            : (launchState ==
                       static_cast<int>(drivingoverhaul::LaunchState::Armed)
                   ? 1
                   : (launchState ==
                                  static_cast<int>(
                                      drivingoverhaul::LaunchState::Disabled) ||
                              launchState == static_cast<int>(
                                                 drivingoverhaul::LaunchState::Cancelled)
                          ? 3
                          : 0)),
        x + w - 0.014f - 0.156f, y + 0.009f, 0.048f);
    drawAssistChip("TC", g_tcMode.load(std::memory_order_relaxed),
                   x + w - 0.014f - 0.104f, y + 0.009f, 0.048f,
                   g_tcCutting.load(std::memory_order_relaxed));
    drawAssistChip("SC", g_scMode.load(std::memory_order_relaxed),
                   x + w - 0.014f - 0.052f, y + 0.009f, 0.048f,
                   g_scCutting.load(std::memory_order_relaxed));
    drawRect(x + 0.014f, y + 0.031f, w - 0.028f, 0.001f, 0x2B2E33FF);

    char gearText[8] = {};
    if (!gearKnown)
        std::snprintf(gearText, sizeof(gearText), "--");
    else if (engaged < first)
        std::snprintf(gearText, sizeof(gearText), "R");
    else
        std::snprintf(gearText, sizeof(gearText), "%d", engaged - first + 1);

    drawText("GEAR", x + 0.014f, y + 0.037f, 0.008f, 0x93A1B2FF, 0);
    drawText(gearText, x + 0.014f, y + 0.045f, 0.048f, 0xFFFFFFFF, 0);

    char speedText[16] = {};
    std::snprintf(speedText, sizeof(speedText), "%.0f", speed);
    drawText(speedText, x + w - 0.014f, y + 0.040f, 0.024f,
             0xFFFFFFFF, 2);
    drawText(metric ? "KM/H" : "MPH", x + w - 0.014f, y + 0.066f,
             0.008f, 0x93A1B2FF, 2);

    const int segments = 24;
    const float barX = x + 0.014f;
    const float barY = y + 0.102f;
    const float barW = w - 0.028f;
    const float gap = 0.0014f;
    float segmentW = (barW - gap * static_cast<float>(segments - 1)) /
                     static_cast<float>(segments);
    if (segmentW < 0.001f)
        segmentW = 0.001f;

    int lit = static_cast<int>(rpm * static_cast<float>(segments) + 0.5f);
    if (lit < 0)
        lit = 0;
    if (lit > segments)
        lit = segments;

    drawRect(barX - 0.003f, barY - 0.003f, barW + 0.006f, 0.016f, 0x33363CFF);
    drawRect(barX - 0.001f, barY - 0.001f, barW + 0.002f, 0.012f, 0x000000FF);
    for (int i = 0; i < segments; ++i) {
        uint32_t on = 0x32D74BFF;
        if (i >= segments - 6) {
            on = flashing ? (flashOn ? 0xFF0000FF : 0x4A0A0AFF) : 0xFF1A1AFF;
        } else if (i >= segments - 12) {
            on = 0xFF8C00FF;
        }
        const uint32_t colour = i < lit ? on : 0x262626FF;
        drawRect(barX + static_cast<float>(i) * (segmentW + gap),
                 barY, segmentW, 0.010f, colour);
    }

    drawText("THR", barX, barY + 0.019f, 0.009f, 0x93A1B2FF, 0);
    const float throttleX = barX + 0.027f;
    const float throttleW = w - 0.055f;
    drawRect(throttleX, barY + 0.020f, throttleW, 0.008f, 0x33363CFF);
    drawRect(throttleX + 0.001f, barY + 0.021f, throttleW - 0.002f, 0.006f, 0x000000FF);
    drawRect(throttleX + 0.001f, barY + 0.021f, (throttleW - 0.002f) * throttle,
             0.006f, 0x35D07FFF);
}

void drawDevHud() {
    if (!g_devMode.load(std::memory_order_relaxed) ||
        !g_inVehicle.load(std::memory_order_relaxed) ||
        g_menuOpen.load(std::memory_order_relaxed))
        return;

    drawRect(0.02f, 0.02f, 0.56f, 0.150f, 0x07080AFF);
    drawRect(0.02f, 0.02f, 0.56f, 0.003f, 0xE8C56AFF);
    drawText("DEV CAM + LAMPS", 0.032f, 0.030f, 0.014f, 0xE8C56AFF, 0);

    char line[160];
    std::snprintf(line, sizeof(line),
                  "model %08X   fwd %.2f   side %.2f   up %.2f",
                  g_telemetryModel.load(std::memory_order_relaxed),
                  g_hoodOffsetForward.load(std::memory_order_relaxed),
                  g_hoodOffsetSide.load(std::memory_order_relaxed),
                  g_hoodOffsetUp.load(std::memory_order_relaxed));
    drawText(line, 0.032f, 0.050f, 0.012f, 0xFFFFFFFF, 0);
    drawText("U/J fwd/back  H/K left/right  I/M up/down", 0.032f, 0.070f, 0.011f,
             0x93A1B2FF, 0);

    const int style = g_hudStyle.load(std::memory_order_relaxed);
    int target = g_lampEditTarget.load(std::memory_order_relaxed);
    if (devEditSlot(style, target) == nullptr) {
        for (int candidate = 0; candidate < kEditCount; ++candidate) {
            if (devEditSlot(style, candidate) != nullptr) {
                target = candidate;
                break;
            }
        }
    }
    const Placement* slot = devEditSlot(style, target);
    if (slot != nullptr) {
        std::snprintf(line, sizeof(line),
                      "%s %s  x %+.3f  y %+.3f  size %.2f  rot %+.1f",
                      hudStyleName(style) != nullptr ? hudStyleName(style) : "-",
                      devEditName(target), slot->x, slot->y, slot->size,
                      slot->rot);
        drawText(line, 0.032f, 0.092f, 0.012f, 0xFFFFFFFF, 0);
        drawText("T next  Arrows move  -/+ size  ,/. rotate", 0.032f, 0.112f,
                 0.011f, 0x93A1B2FF, 0);
    } else {
        drawText("this style has no movable readout", 0.032f, 0.092f, 0.011f,
                 0x93A1B2FF, 0);
        drawText("T next item  Arrows move  -/+ size", 0.032f, 0.112f, 0.011f,
                 0x93A1B2FF, 0);
    }
}

void adjustManualGear(int direction) {
    if (g_mode.load(std::memory_order_relaxed) != kModeManual ||
        !g_inVehicle.load(std::memory_order_relaxed))
        return;

    int gear = g_manualGear.load(std::memory_order_relaxed);
    if (gear < 0)
        return;

    gear += direction;
    if (gear < 0)
        gear = 0;
    if (gear > 15)
        gear = 15;
    g_manualGear.store(gear, std::memory_order_relaxed);
    g_manualRefused.store(false, std::memory_order_relaxed);
}

void adjustHoodOffset(int axis, float delta) {
    if (axis == 0) {
        const float value = clampValue(g_hoodOffsetForward.load() + delta, -1.0f, 3.0f);
        g_hoodOffsetForward.store(value);
    } else if (axis == 1) {
        const float value = clampValue(g_hoodOffsetSide.load() + delta, -1.0f, 1.0f);
        g_hoodOffsetSide.store(value);
    } else {
        const float value = clampValue(g_hoodOffsetUp.load() + delta, -0.5f, 1.5f);
        g_hoodOffsetUp.store(value);
    }
    g_configDirty.store(true);
}

// Dev mode: nudge the selected readout on the active picture style. The offsets
// are window fractions and belong to that style alone, so tuning the cluster
// cannot move the Twin's lamps or the AMG gear field.
void adjustDevOffset(float dx, float dy) {
    const int style = g_hudStyle.load(std::memory_order_relaxed);
    Placement* slot =
        devEditSlot(style, g_lampEditTarget.load(std::memory_order_relaxed));
    if (slot == nullptr)
        return;

    slot->x = clampValue(slot->x + dx, -0.25f, 0.25f);
    slot->y = clampValue(slot->y + dy, -0.25f, 0.25f);
    g_configDirty.store(true);
}

// ,/. rotates the selected arc (the fuel bar) in degrees.
void adjustDevRotation(float delta) {
    const int style = g_hudStyle.load(std::memory_order_relaxed);
    Placement* slot =
        devEditSlot(style, g_lampEditTarget.load(std::memory_order_relaxed));
    if (slot == nullptr)
        return;

    slot->rot = clampValue(slot->rot + delta, -180.0f, 180.0f);
    g_configDirty.store(true);
}

// -/+ steps the selected readout's text size (a multiplier, not pixels).
void adjustDevSize(float delta) {
    const int style = g_hudStyle.load(std::memory_order_relaxed);
    Placement* slot =
        devEditSlot(style, g_lampEditTarget.load(std::memory_order_relaxed));
    if (slot == nullptr)
        return;

    slot->size = clampValue(slot->size + delta, 0.40f, 3.00f);
    g_configDirty.store(true);
}

// T steps through the readouts the active style actually has; a style with a
// single editable item simply stays on it.
void cycleDevEditTarget() {
    const int style = g_hudStyle.load(std::memory_order_relaxed);
    const int target = g_lampEditTarget.load(std::memory_order_relaxed);
    for (int step = 1; step <= kEditCount; ++step) {
        const int candidate = (target + step) % kEditCount;
        if (devEditSlot(style, candidate) != nullptr) {
            g_lampEditTarget.store(candidate, std::memory_order_relaxed);
            return;
        }
    }
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (isUpNow || wasDownBefore)
        return;

    const int binding = g_bindingItem.load(std::memory_order_relaxed);
    if (binding >= 0) {
        if (key == VK_ESCAPE || key == VK_BACK) {
            g_bindingItem.store(-1, std::memory_order_relaxed);
            return;
        }
        if (reservedActionKey(static_cast<int>(key)) ||
            (binding == 10 && key == static_cast<DWORD>(g_hudKey.load())) ||
            (binding == 11 && key == static_cast<DWORD>(g_hoodCamKey.load()))) {
            notify("Driving Overhaul: that key is reserved");
            g_bindingItem.store(-1, std::memory_order_relaxed);
            return;
        }
        if (binding == 5)
            g_upshiftKey.store(static_cast<int>(key), std::memory_order_relaxed);
        else if (binding == 6)
            g_downshiftKey.store(static_cast<int>(key), std::memory_order_relaxed);
        else if (binding == 10)
            g_hoodCamKey.store(static_cast<int>(key), std::memory_order_relaxed);
        else if (binding == 11)
            g_hudKey.store(static_cast<int>(key), std::memory_order_relaxed);
        g_bindingItem.store(-1, std::memory_order_relaxed);
        g_configDirty.store(true, std::memory_order_relaxed);
        return;
    }

    if (!g_menuOpen.load(std::memory_order_relaxed)) {
        if (key == static_cast<DWORD>(g_hoodCamKey.load(std::memory_order_relaxed))) {
            g_hoodCamRequest.store(true, std::memory_order_relaxed);
            return;
        }
        if (g_devMode.load(std::memory_order_relaxed)) {
            if (key == 'U') {
                adjustHoodOffset(0, 0.01f);
                return;
            }
            if (key == 'J') {
                adjustHoodOffset(0, -0.01f);
                return;
            }
            if (key == 'H') {
                adjustHoodOffset(1, -0.01f);
                return;
            }
            if (key == 'K') {
                adjustHoodOffset(1, 0.01f);
                return;
            }
            if (key == 'I') {
                adjustHoodOffset(2, 0.01f);
                return;
            }
            if (key == 'M') {
                adjustHoodOffset(2, -0.01f);
                return;
            }
            if (key == 'T') {
                cycleDevEditTarget();
                return;
            }
            if (key == VK_LEFT) {
                adjustDevOffset(-0.002f, 0.0f);
                return;
            }
            if (key == VK_RIGHT) {
                adjustDevOffset(0.002f, 0.0f);
                return;
            }
            if (key == VK_UP) {
                adjustDevOffset(0.0f, -0.002f);
                return;
            }
            if (key == VK_DOWN) {
                adjustDevOffset(0.0f, 0.002f);
                return;
            }
            if (key == VK_OEM_MINUS || key == VK_SUBTRACT) {
                adjustDevSize(-0.02f);
                return;
            }
            if (key == VK_OEM_PLUS || key == VK_ADD) {
                adjustDevSize(0.02f);
                return;
            }
            if (key == VK_OEM_COMMA) {
                adjustDevRotation(-0.5f);
                return;
            }
            if (key == VK_OEM_PERIOD) {
                adjustDevRotation(0.5f);
                return;
            }
        }
        if (key == static_cast<DWORD>(g_hudKey.load(std::memory_order_relaxed))) {
            toggleHud();
            return;
        }
        if (key == static_cast<DWORD>(g_upshiftKey.load(std::memory_order_relaxed))) {
            adjustManualGear(1);
            return;
        }
        if (key == static_cast<DWORD>(g_downshiftKey.load(std::memory_order_relaxed))) {
            adjustManualGear(-1);
            return;
        }
    }

    if (key == VK_F11) {
        g_menuOpen.store(!g_menuOpen.load(std::memory_order_relaxed),
                         std::memory_order_relaxed);
        return;
    }

    if (!g_menuOpen.load(std::memory_order_relaxed)) {
        if (key == VK_F12)
            cycleMode();
        return;
    }

    const int page = g_menuPage.load(std::memory_order_relaxed);
    const int selected = g_menuIndex.load(std::memory_order_relaxed);
    const int item = pageItemAt(page, selected);
    switch (key) {
    case VK_TAB:
        changeMenuTab(1);
        break;
    case VK_UP:
        moveMenuSelection(-1);
        break;
    case VK_DOWN:
        moveMenuSelection(1);
        break;
    case VK_LEFT:
        adjustMenuItem(item, -1);
        break;
    case VK_RIGHT:
        adjustMenuItem(item, 1);
        break;
    case VK_RETURN:
        activateMenuItem(item, false);
        break;
    case VK_BACK:
    case VK_ESCAPE:
        g_menuOpen.store(false, std::memory_order_relaxed);
        break;
    case VK_F12:
        cycleMode();
        break;
    default:
        break;
    }
}

// ViceHook 0.28.1 exports gameFieldGet: engine speed and the gearbox numbers
// by name, found in the running build. Resolved dynamically so the plugin still
// loads on older loaders, where the gearbox hook stays the only source.
typedef BOOL (*GameFieldGetFn)(Entity, const char*, double*);

GameFieldGetFn gameFieldGetProc() {
    static GameFieldGetFn proc = []() -> GameFieldGetFn {
        HMODULE module = GetModuleHandleW(L"ViceHook.dll");
        if (module == nullptr)
            return nullptr;
        return reinterpret_cast<GameFieldGetFn>(
            GetProcAddress(module, "gameFieldGet"));
    }();
    return proc;
}

bool readVehicleField(Entity vehicle, const char* name, float& out) {
    const GameFieldGetFn proc = gameFieldGetProc();
    if (proc == nullptr)
        return false;
    double value = 0.0;
    if (!proc(vehicle, name, &value))
        return false;
    out = static_cast<float>(value);
    return true;
}

// VISE 1.0.2.1 research (docs/re-deep/vehicles-driving-traffic-1.0.2.1.md):
// setting a driver's control input directly. Held every frame, the written
// value replaces the pad's, so the limiter can dip the throttle while the
// driver still has RT down. The keys are the same ones vehicleControl() reads:
// brake 0x0E83633C, throttle 0xEA0151DC.
bool setVehicleControlInput(Entity vehicle, std::uint32_t key, float value) {
    static const bool available = nativeExists(0x67ECBD982B3D09A5ull) != 0;
    if (!available)
        return false;
    vh::invoke<void>(0x67ECBD982B3D09A5ull, vehicle, key, value, 0);
    return true;
}

bool setVehicleControlOverride(Entity vehicle, bool on) {
    static const bool available = nativeExists(0x25E1A7CCE49C0CF5ull) != 0;
    if (!available)
        return false;
    vh::invoke<void>(0x25E1A7CCE49C0CF5ull, vehicle, on ? TRUE : FALSE);
    return true;
}

// VISE 1.0.2.1 research: VEHICLE::_GET_VEHICLE_WHEEL_TRACTION. The SDK does
// not name it; it takes an entity and returns a float. Its exact range is
// calibrated in-game before the value is trusted (see assists.h).
float wheelTraction(Entity vehicle) {
    static const bool available =
        nativeExists(0x44D7211106D733B8ull) != 0;
    if (!available)
        return NAN;
    return vh::invoke<float>(0x44D7211106D733B8ull, vehicle);
}

// GET_ENTITY_SPEED_VECTOR. The generated wrapper types the first parameter as
// a Vector3 by mistake; call the native by id with the entity instead.
Vector3 speedVector(Entity vehicle) {
    static const bool available =
        nativeExists(0x95BE623A0D24F67Eull) != 0;
    if (!available)
        return Vector3{};
    return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, vehicle, FALSE);
}

// VISE 1.0.2.1 research: VEHICLE::_TRY_GET_VEHICLE_CONTROL_INPUT_VALUE.
// The throttle key is 0xEA0151DC; the brake trigger reads as negative.
// This works for keyboard and pad drivers and does not depend on ViceHook's
// getPadState bridge, which some VISE builds do not populate.
float vehicleControl(Entity vehicle, std::uint32_t key) {
    static const bool available =
        nativeExists(0x2FB102F52A8CC950ull) != 0;
    if (!available)
        return NAN;
    float value = 0.0f;
    const BOOL ok = vh::invoke<BOOL>(
        0x2FB102F52A8CC950ull, vehicle, key,
        reinterpret_cast<std::uint64_t>(&value));
    if (!ok || !std::isfinite(value))
        return NAN;
    return value;
}

float vehicleThrottle(Entity vehicle) {
    const float value = vehicleControl(vehicle, 0xEA0151DCu);
    return std::isfinite(value) ? std::fmax(value, 0.0f) : NAN;
}

float vehicleBrake(Entity vehicle) {
    const float value = vehicleControl(vehicle, 0x0E83633Cu);
    return std::isfinite(value) ? std::fmax(value, 0.0f) : NAN;
}

float vehicleHandbrake(Entity vehicle) {
    const float value = vehicleControl(vehicle, 0x281E61A5u);
    return std::isfinite(value) ? std::fmax(value, 0.0f) : NAN;
}

float vehicleSteering(Entity vehicle) {
    static const bool available =
        nativeExists(0x44C7D18B3358FD04ull) != 0;
    if (!available || !VEHICLE::GET_PED_IN_VEHICLE_SEAT(vehicle, -1).valid())
        return NAN;
    return vh::invoke<float>(0x44C7D18B3358FD04ull, vehicle);
}

void scriptMain() {
    uint64_t noGameBaseSince = 0;
    bool loggedBridge = false;
    for (;;) {
        static uint64_t lastFrameMs = 0;
        const uint64_t frameNow = GetTickCount64();
        const float dtSec =
            lastFrameMs == 0
                ? 0.0f
                : std::fmin(static_cast<float>(frameNow - lastFrameMs) / 1000.0f, 0.1f);
        lastFrameMs = frameNow;

        if (!g_configLoaded.load(std::memory_order_relaxed)) {
            loadConfig();
            g_configLoaded.store(true, std::memory_order_relaxed);
        }

        if (!loggedBridge) {
            char diagnostic[160];
            std::snprintf(diagnostic, sizeof(diagnostic),
                          "Driving Overhaul: bridge 0x%08X game 0x%08X",
                          getHookVersion(), getGameVersion());
            logLine(diagnostic);
            loggedBridge = true;
        }

        if (g_configDirty.exchange(false, std::memory_order_relaxed))
            saveConfig();

        if (!g_updateStarted.exchange(true, std::memory_order_relaxed))
            drivingoverhaul::startUpdateCheck();

        if (!g_updateNotified.load(std::memory_order_relaxed) &&
            drivingoverhaul::updateCheckFinished()) {
            g_updateNotified.store(true, std::memory_order_relaxed);
            if (drivingoverhaul::updateAvailable()) {
                char message[160];
                std::snprintf(message, sizeof(message),
                              "Driving Overhaul: update %s available",
                              drivingoverhaul::updateTag());
                notify(message);
                logLine(message);
            }
        }

        // The hook also feeds the HUD while in Normal; Normal only skips the
        // gearbox writes.
        if (!g_hookEnabled && !g_installFailed) {
            if (getGameBase() == nullptr) {
                if (noGameBaseSince == 0)
                    noGameBaseSince = GetTickCount64();
                if (GetTickCount64() - noGameBaseSince > 5000) {
                    g_installFailed = true;
                    logLine("Driving Overhaul: game base unavailable after 5s; hook not installed");
                    notify(
                        "Driving Overhaul: hook unavailable; see ViceHook.log");
                    continue;
                }
                WAIT(100);
                continue;
            }
            noGameBaseSince = 0;
            if (!installHook()) {
                g_installFailed = true;
                g_mode.store(kModeNormal, std::memory_order_relaxed);
                notify("Driving Overhaul: hook failed; see ViceHook.log");
            }
        }

        VhPad pad{};
        getPadState(&pad);

        const Ped player = PLAYER::PLAYER_PED_ID();
        const bool seated = PED::IS_PED_SITTING_IN_ANY_VEHICLE(player) &&
                            !PED::IS_PED_ON_FOOT(player);
        g_inVehicle.store(seated, std::memory_order_relaxed);
        if (!seated) {
            // Out of the car the cluster readings mean nothing: unknown, so no
            // needle is drawn rather than the last car's fuel level.
            g_fuelLevel.store(-1.0f, std::memory_order_relaxed);
            g_coolantC.store(-1000.0f, std::memory_order_relaxed);
            g_indicatorLeft.store(false, std::memory_order_relaxed);
            g_indicatorRight.store(false, std::memory_order_relaxed);
        }

        float speed = 0.0f;
        float slip = 0.0f;
        Entity vehicle{};
        bool onGround = false;
        if (seated) {
            vehicle = PED::GET_VEHICLE_PED_IS_USING(player, FALSE);
            speed = ENTITY::GET_ENTITY_SPEED(vehicle);
            g_telemetryModel.store(ENTITY::GET_ENTITY_MODEL(vehicle),
                                   std::memory_order_relaxed);

            const Vector3 velocity = speedVector(vehicle);
            const Vector3 forward = ENTITY::GET_ENTITY_FORWARD_VECTOR(vehicle);
            const float forwardSpeed = velocity.x * forward.x +
                                       velocity.y * forward.y +
                                       velocity.z * forward.z;
            const float lateralX = velocity.x - forward.x * forwardSpeed;
            const float lateralY = velocity.y - forward.y * forwardSpeed;
            const float lateralSpeed =
                std::sqrt(lateralX * lateralX + lateralY * lateralY);
            slip = std::atan2(lateralSpeed,
                              std::fmax(std::fabs(forwardSpeed), 1.0f)) *
                   57.2958f;

            onGround = !ENTITY::IS_ENTITY_IN_AIR(vehicle) &&
                       ENTITY::GET_ENTITY_UPRIGHT_VALUE(vehicle) > 0.7f;
        }
        const float padThrottle =
            static_cast<float>(pad.rightTrigger) / 255.0f;
        const float controlThrottle =
            seated ? vehicleThrottle(vehicle) : NAN;
        const float throttleInput = std::isfinite(controlThrottle)
                                        ? std::fmax(controlThrottle, padThrottle)
                                        : padThrottle;
        g_rightTrigger.store(throttleInput, std::memory_order_relaxed);
        if (seated)
            g_telemetryThrottle.store(throttleInput, std::memory_order_relaxed);
        g_telemetrySpeed.store(speed, std::memory_order_relaxed);

        const bool hoodRequested =
            g_hoodCamRequest.exchange(false, std::memory_order_relaxed);

        if (g_hoodCamActive &&
            (!seated || !vehicle.valid() ||
             !(g_hoodCamVehicle == vehicle) ||
             !ENTITY::DOES_ENTITY_EXIST(vehicle))) {
            stopHoodCam();
        }

        if (hoodRequested) {
            if (!seated || !vehicle.valid()) {
                notify("Driving Overhaul: hood camera needs a car");
            } else if (g_hoodCamActive) {
                stopHoodCam();
                notify("Driving Overhaul: hood camera off");
            } else if (startHoodCam(vehicle)) {
                notify("Driving Overhaul: hood camera on");
            } else {
                notify("Driving Overhaul: hood camera unavailable");
            }
        }

        if (g_hoodCamActive && seated && g_hoodCamVehicle == vehicle &&
            ENTITY::DOES_ENTITY_EXIST(vehicle)) {
            CAM::SET_CAM_COORD(g_hoodCam, hoodCamPosition(vehicle), FALSE);
            const Vector3 rotation = ENTITY::GET_ENTITY_ROTATION(vehicle, 2);
            CAM::SET_CAM_ROT(g_hoodCam, rotation, 2, FALSE);
        }

        const drivingoverhaul::AssistMode tcMode =
            drivingoverhaul::assistModeFromInt(g_tcMode.load(std::memory_order_relaxed));
        const drivingoverhaul::AssistMode scMode =
            drivingoverhaul::assistModeFromInt(g_scMode.load(std::memory_order_relaxed));

        drivingoverhaul::LaunchInput launchInput{};
        launchInput.enabled = g_launchEnabled.load(std::memory_order_relaxed);
        launchInput.inVehicle = seated && vehicle.valid();
        // Raw triggers, not the vehicle controls: the limiter below clamps the
        // throttle control, and the state machine must not see its own clamp.
        launchInput.throttle = static_cast<float>(pad.rightTrigger) / 255.0f;
        launchInput.brake = static_cast<float>(pad.leftTrigger) / 255.0f;
        launchInput.speedMps = speed;
        launchInput.rpmShare = g_telemetryRpm.load(std::memory_order_relaxed);
        launchInput.wheelTraction =
            seated && vehicle.valid() ? wheelTraction(vehicle) : NAN;

        drivingoverhaul::LaunchConfig launchConfig{};
        launchConfig.targetRpm = g_launchRpm.load(std::memory_order_relaxed);
        const drivingoverhaul::LaunchOutput launch = drivingoverhaul::computeLaunch(
            launchInput, GetTickCount64(),
            static_cast<drivingoverhaul::LaunchState>(
                g_launchState.load(std::memory_order_relaxed)),
            launchConfig);
        g_launchState.store(static_cast<int>(launch.state),
                            std::memory_order_relaxed);

        const bool launchActive =
            launch.state == drivingoverhaul::LaunchState::Armed ||
            launch.state == drivingoverhaul::LaunchState::Holding ||
            launch.state == drivingoverhaul::LaunchState::Launched;

        // RB+A opens and closes the menu whether or not it is already open, so
        // it runs before the bindings loop (which then sees the new state).
        handleMenuPadToggle(pad, seated);

        // Configurable pad buttons: drive mode (RB), traction control (D-pad
        // down), stability control (D-pad right) and the two Manual gear
        // shifts (B up, X down). Edge triggered, ignored while the F11
        // menu is open or launch control has the car. The three settings get a
        // 250 ms guard so a held button toggles once; a shift must fire on
        // every distinct press, so it has none, and holding it shifts once
        // because only the rising edge counts.
        {
            const int bindings[5] = {
                g_modeButton.load(std::memory_order_relaxed),
                g_tcButton.load(std::memory_order_relaxed),
                g_scButton.load(std::memory_order_relaxed),
                g_upshiftPad.load(std::memory_order_relaxed),
                g_downshiftPad.load(std::memory_order_relaxed)};
            static int lastBinding[5] = {-1, -1, -1, -1, -1};
            static bool held[5] = {false, false, false, false, false};
            static uint64_t lastToggle[3] = {0, 0, 0};
            // On foot these buttons do nothing: drive mode, TC, SC and the
            // shifts are driving controls, and a stray press should not change
            // them while walking, in a cutscene or in a menu.
            const bool blocked = !drivingoverhaul::padDrivingActionsAllowed(
                seated, g_menuOpen.load(std::memory_order_relaxed), launchActive);
            for (int i = 0; i < 5; ++i) {
                if (bindings[i] != lastBinding[i]) {
                    lastBinding[i] = bindings[i];
                    held[i] = false;
                }
                const bool down =
                    drivingoverhaul::padButtonDown(pad.buttons, bindings[i]);
                // TC and SC can be locked so a hand slipping on the pad mid-drive
                // does not switch an assist off without the menu.
                const bool lockedAssist =
                    (i == 1 || i == 2) &&
                    g_lockAssistButtons.load(std::memory_order_relaxed);
                if (down && !held[i] && !blocked && !lockedAssist) {
                    if (i == 3) {
                        adjustManualGear(1);
                    } else if (i == 4) {
                        adjustManualGear(-1);
                    } else {
                        const uint64_t now = GetTickCount64();
                        if (now - lastToggle[i] >= 250) {
                            lastToggle[i] = now;
                            if (i == 0)
                                cycleMode();
                            else if (i == 1)
                                cycleTcMode();
                            else
                                cycleScMode();
                        }
                    }
                }
                held[i] = down;
            }
        }

        static int lastTcMode = -1;
        if (tcMode != drivingoverhaul::assistModeFromInt(lastTcMode)) {
            if (g_lastAssistVehicle.valid())
                VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(
                    g_lastAssistVehicle, 1.0f);
            g_powerCutActive = false;
            g_powerCutVehicle = Entity{};
            g_smoothedPowerScale = 1.0f;
            lastTcMode = static_cast<int>(tcMode);
        }

        // Cleared here, set again below if an assist bites this frame, so the
        // lamps cannot stay lit after the car comes back under control.
        g_tcCutting.store(false, std::memory_order_relaxed);
        g_scCutting.store(false, std::memory_order_relaxed);
        g_handbrakeOn.store(false, std::memory_order_relaxed);

        if (seated && vehicle.valid()) {
            // Engine speed and gear straight from the game's fields: no
            // gearbox-hook identification needed, so the HUD, assists and
            // launch control work from the first frame in any car.
            float fieldValue = 0.0f;
            float redline = 0.0f;
            if (readVehicleField(vehicle, "vehicle.engine.speed", fieldValue) &&
                std::isfinite(fieldValue) &&
                readVehicleField(vehicle, "vehicle.engine.redline_speed", redline) &&
                std::isfinite(redline) && redline > 1.0f) {
                g_telemetryRpm.store(fieldValue / redline,
                                     std::memory_order_relaxed);
            }
            if (readVehicleField(vehicle, "vehicle.gearbox.current_gear", fieldValue))
                g_telemetryGear.store(static_cast<int>(fieldValue),
                                      std::memory_order_relaxed);
            if (readVehicleField(vehicle, "vehicle.gearbox.first_forward_gear", fieldValue))
                g_telemetryFirst.store(static_cast<int>(fieldValue),
                                       std::memory_order_relaxed);

            // Fuel, coolant and indicator state are not in the SDK's native
            // table, so the build is asked for candidate field names once and the
            // first that answers is remembered. A source that never answers
            // leaves the reading unknown, and the HUD draws no needle for it.
            static const char* fuelField = nullptr;
            static const char* coolantField = nullptr;
            static const char* indicatorLeftField = nullptr;
            static const char* indicatorRightField = nullptr;
            static const char* const kFuelNames[] = {
                "vehicle.engine.fuel", "vehicle.engine.fuel_level",
                "vehicle.fuel", "vehicle.fuel.level"};
            static const char* const kCoolantNames[] = {
                "vehicle.engine.temperature", "vehicle.engine.coolant_temperature",
                "vehicle.coolant.temperature"};
            static const char* const kIndicatorLeftNames[] = {
                "vehicle.lights.indicator_left", "vehicle.lights.indicator",
                "vehicle.lights.hazard"};
            static const char* const kIndicatorRightNames[] = {
                "vehicle.lights.indicator_right", "vehicle.lights.indicator",
                "vehicle.lights.hazard"};

            // Fuel: VISE's 1.0.2.1 RE lists exactly one reader,
            // _GET_VEHICLE_PETROL_CAPACITY_AND_LEVEL (0x9D3825FF88C2ACF0), and
            // it returns through two out pointers. A plugin VM normally hands the
            // native a pointer to its own argument cell rather than ours, so try
            // it, log what came back, and only trust a sane capacity.
            float clusterValue = 0.0f;
            float fuelCapacity = 0.0f;
            float fuelLevelRaw = 0.0f;
            static const bool fuelNativeExists =
                nativeExists(0x9D3825FF88C2ACF0ull) != 0;
            if (fuelNativeExists) {
                vh::invoke<void>(
                    0x9D3825FF88C2ACF0ull, vehicle,
                    reinterpret_cast<std::uintptr_t>(&fuelCapacity),
                    reinterpret_cast<std::uintptr_t>(&fuelLevelRaw));
            }
            const bool fuelFromNative = fuelCapacity > 0.0f &&
                                        std::isfinite(fuelCapacity) &&
                                        std::isfinite(fuelLevelRaw);

            if (fuelField == nullptr && !fuelFromNative) {
                for (const char* name : kFuelNames) {
                    if (readVehicleField(vehicle, name, clusterValue)) {
                        fuelField = name;
                        break;
                    }
                }
            }
            if (fuelFromNative) {
                g_fuelLevel.store(
                    clampValue(fuelLevelRaw / fuelCapacity, 0.0f, 1.0f),
                    std::memory_order_relaxed);
            } else {
                g_fuelLevel.store(fuelField != nullptr &&
                                          readVehicleField(vehicle, fuelField,
                                                           clusterValue)
                                      ? clampValue(clusterValue, 0.0f, 1.0f)
                                      : -1.0f,
                                  std::memory_order_relaxed);
            }

            if (coolantField == nullptr) {
                for (const char* name : kCoolantNames) {
                    if (readVehicleField(vehicle, name, clusterValue)) {
                        coolantField = name;
                        break;
                    }
                }
            }
            g_coolantC.store(coolantField != nullptr &&
                                     readVehicleField(vehicle, coolantField, clusterValue)
                                 ? clusterValue
                                 : -1000.0f,
                             std::memory_order_relaxed);

            if (indicatorLeftField == nullptr) {
                for (const char* name : kIndicatorLeftNames) {
                    if (readVehicleField(vehicle, name, clusterValue)) {
                        indicatorLeftField = name;
                        break;
                    }
                }
            }
            if (indicatorRightField == nullptr) {
                for (const char* name : kIndicatorRightNames) {
                    if (readVehicleField(vehicle, name, clusterValue)) {
                        indicatorRightField = name;
                        break;
                    }
                }
            }
            g_indicatorLeft.store(
                indicatorLeftField != nullptr &&
                    readVehicleField(vehicle, indicatorLeftField, clusterValue) &&
                    clusterValue > 0.5f,
                std::memory_order_relaxed);
            g_indicatorRight.store(
                indicatorRightField != nullptr &&
                    readVehicleField(vehicle, indicatorRightField, clusterValue) &&
                    clusterValue > 0.5f,
                std::memory_order_relaxed);

            // Say once per session which of them this build answered. Without
            // this line a missing needle is indistinguishable from a wrong field
            // name, and the answer costs one log entry instead of a guessing game.
            static bool loggedClusterSources = false;
            if (!loggedClusterSources) {
                loggedClusterSources = true;
                char line[320] = {};
                std::snprintf(line, sizeof(line),
                              "cluster sources: fuel_field=%s fuel_native=%s "
                              "coolant=%s left=%s right=%s",
                              fuelField != nullptr ? fuelField : "none",
                              fuelFromNative ? "ok" : "no",
                              coolantField != nullptr ? coolantField : "none",
                              indicatorLeftField != nullptr
                                  ? indicatorLeftField
                                  : "none",
                              indicatorRightField != nullptr
                                  ? indicatorRightField
                                  : "none");
                logLine(line);
            }

            if (g_clusterProbe.load(std::memory_order_relaxed)) {
                static std::uint64_t lastProbe = 0;
                const std::uint64_t nowMs = GetTickCount64();
                if (nowMs - lastProbe >= 1000) {
                    lastProbe = nowMs;
                    static const char* const kProbeNames[] = {
                        "vehicle.engine.fuel", "vehicle.engine.fuel_level",
                        "vehicle.fuel", "vehicle.fuel.level",
                        "vehicle.engine.temperature",
                        "vehicle.engine.coolant_temperature",
                        "vehicle.coolant.temperature",
                        "vehicle.lights.indicator_left",
                        "vehicle.lights.indicator_right",
                        "vehicle.lights.indicator", "vehicle.lights.hazard",
                        "vehicle.lights.indicator_state"};
                    for (const char* name : kProbeNames) {
                        float value = 0.0f;
                        if (!readVehicleField(vehicle, name, value))
                            continue;
                        char line[160] = {};
                        std::snprintf(line, sizeof(line),
                                      "cluster probe: %s = %.3f", name, value);
                        logLine(line);
                    }
                }
            }

            static bool loggedRpmSource = false;
            if (!loggedRpmSource) {
                loggedRpmSource = true;
                logLine(readVehicleField(vehicle, "vehicle.engine.speed", fieldValue)
                            ? "Driving Overhaul: engine fields available (0.28+)"
                            : "Driving Overhaul: engine fields unavailable; gearbox hook in use");
            }

            // A torque cut cannot hold engine speed at a standstill:
            // revs the engine for the burnout regardless of power. Launch
            // control therefore writes the driver's inputs itself (VISE's
            // 1.0.2.1 research): brake held, throttle bang-banged around the
            // target RPM. Releasing the override hands the pad back.
            if (launch.state == drivingoverhaul::LaunchState::Armed ||
                launch.state == drivingoverhaul::LaunchState::Holding) {
                const bool over = launchInput.rpmShare >= launchConfig.targetRpm;
                setVehicleControlOverride(vehicle, true);
                setVehicleControlInput(vehicle, 0x0E83633Cu, 1.0f);   // brake
                setVehicleControlInput(vehicle, 0x281E61A5u, 1.0f);   // handbrake
                setVehicleControlInput(vehicle, 0xEA0151DCu, over ? 0.0f : 1.0f);
                g_launchOverrideVehicle = vehicle;
            } else if (launch.state == drivingoverhaul::LaunchState::Launched) {
                // Off the line: release the brake and handbrake, and trim the
                // throttle while the driven wheels are spinning so the car
                // accelerates instead of smoking the tyres.
                setVehicleControlOverride(vehicle, true);
                setVehicleControlInput(vehicle, 0x0E83633Cu, 0.0f);
                setVehicleControlInput(vehicle, 0x281E61A5u, 0.0f);
                setVehicleControlInput(vehicle, 0xEA0151DCu,
                                       launch.powerScale < 0.5f ? 0.0f : 1.0f);
                g_launchOverrideVehicle = vehicle;
            }

            drivingoverhaul::AssistInput assistInput{};
            assistInput.throttle = throttleInput;
            assistInput.speedMps = speed;
            assistInput.slipDegrees = slip;
            assistInput.wheelTraction = launchInput.wheelTraction;
            assistInput.onGround = onGround;
            assistInput.handbrake = vehicleHandbrake(vehicle) > 0.1f;
            g_handbrakeOn.store(assistInput.handbrake,
                                std::memory_order_relaxed);

            // Straight-line spin, from the gearbox itself: the traction probe
            // returns a constant on this build, so the rpm/speed ratio is the
            // only signal that survives at speed.
            drivingoverhaul::SlipRatioInput slipInput;
            slipInput.gear = g_telemetryGear.load(std::memory_order_relaxed);
            slipInput.firstGear =
                g_telemetryFirst.load(std::memory_order_relaxed);
            slipInput.rpmShare = g_telemetryRpm.load(std::memory_order_relaxed);
            slipInput.speedKph = speed * 3.6f;
            slipInput.throttle =
                std::isfinite(throttleInput) ? throttleInput : 0.0f;
            slipInput.nowMs = GetTickCount64();
            const drivingoverhaul::SlipResult slipResult =
                drivingoverhaul::updateSlipRatio(g_slipState, slipInput);
            const bool wheelspin = slipResult.spinning;
            assistInput.wheelspin = wheelspin;
            assistInput.slipSeverity = slipResult.severity;

            const drivingoverhaul::AssistConfig assistConfig{
                g_tcCutNormal.load(std::memory_order_relaxed),
                g_tcCutSport.load(std::memory_order_relaxed),
                g_scSlipNormal.load(std::memory_order_relaxed),
                g_scSlipSport.load(std::memory_order_relaxed)};
            const drivingoverhaul::AssistOutput assist =
                drivingoverhaul::computeAssists(tcMode, scMode, assistInput,
                                                assistConfig);

            // The lamps report the assist's own output, before launch control
            // and the brake assist get a say. Held for a moment after the cut
            // ends: the traction probe flickers frame to frame at speed, and
            // without the hold the lamp reads as off while the car is still
            // spinning hardest.
            static std::uint64_t tcLastActive = 0;
            static std::uint64_t scLastActive = 0;
            const std::uint64_t lampNow = GetTickCount64();
            const bool tcCutting = assist.powerScale < 0.999f;
            const bool scCutting = assist.stabilityCut > 0.0f;
            if (tcCutting)
                tcLastActive = lampNow;
            if (scCutting)
                scLastActive = lampNow;
            g_tcCutting.store(
                drivingoverhaul::lampLit(tcCutting, lampNow, tcLastActive),
                std::memory_order_relaxed);
            g_scCutting.store(
                drivingoverhaul::lampLit(scCutting, lampNow, scLastActive),
                std::memory_order_relaxed);

            float targetPower = assist.powerScale;
            if (assist.stabilityCut > 0.0f) {
                const float escPower = 1.0f - 0.35f * assist.stabilityCut;
                if (escPower < targetPower)
                    targetPower = escPower;
            }
            // Launch control owns the torque while it is holding the revs or
            // launching; the TC low-speed cut would otherwise fight it.
            if (launchActive)
                targetPower = launch.powerScale;
            if (assistInput.handbrake)
                g_smoothedPowerScale = 1.0f;

            if (launchActive) {
                // The limiter and the crackle cuts must land on the exact frame;
                // smoothing would blur them into a constant torque cut.
                g_smoothedPowerScale = targetPower;
            } else {
                const float rate =
                    targetPower < g_smoothedPowerScale ? 0.30f : 0.08f;
                g_smoothedPowerScale +=
                    (targetPower - g_smoothedPowerScale) * rate;
            }
            if (std::fabs(g_smoothedPowerScale - 1.0f) < 0.002f)
                g_smoothedPowerScale = 1.0f;

            writeTelemetry(vehicle, speed, slip, assist,
                           g_telemetryModel.load(std::memory_order_relaxed),
                           g_telemetryGear.load(std::memory_order_relaxed),
                           g_telemetryFirst.load(std::memory_order_relaxed),
                           static_cast<int>(tcMode), static_cast<int>(scMode),
                           wheelspin);

            // Only write the torque multiplier while the assist is actually
            // cutting power. Calling it with 1.0 every frame can override a
            // vehicle's native/base multiplier and makes cars feel faster.
            if (g_smoothedPowerScale < 0.999f) {
                VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(
                    vehicle, g_smoothedPowerScale);
                g_powerCutVehicle = vehicle;
                g_powerCutActive = true;
            } else if (g_powerCutActive && g_powerCutVehicle == vehicle) {
                VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(vehicle, 1.0f);
                g_powerCutActive = false;
                g_powerCutVehicle = Entity{};
            }

            // Brake assist. Skipped while launch control owns the inputs (it
            // writes brake/handbrake itself), and completely inert at stock
            // strength 1.0 / bias 0.0.
            const float brakeStrength =
                g_brakeStrength.load(std::memory_order_relaxed);
            const float brakeBias = g_brakeBias.load(std::memory_order_relaxed);
            const bool brakeAssistEnabled =
                std::fabs(brakeStrength - 1.0f) >= 0.02f ||
                std::fabs(brakeBias) >= 0.05f;
            drivingoverhaul::BrakeAssistOutput brakeOut{};
            if (!launchActive && brakeAssistEnabled) {
                brakeOut = drivingoverhaul::computeBrakeAssist(
                    vehicleBrake(vehicle), vehicleThrottle(vehicle), speed,
                    brakeStrength, brakeBias, dtSec);
            }

            if (brakeOut.active) {
                vh::invoke<void>(0xA1F1DEE0AEDBD5CFull, vehicle,
                                 brakeOut.brakeAmount);
                g_brakeVehicle = vehicle;
                g_brakeApplied = true;

                if (brakeOut.speedScale < 0.999f) {
                    Vector3 velocity = speedVector(vehicle);
                    // The velocity getter is unnamed in the SDK and returns a
                    // zero vector when it is missing; never write that back or
                    // the car would stop dead.
                    const float magnitude = std::sqrt(
                        velocity.x * velocity.x + velocity.y * velocity.y +
                        velocity.z * velocity.z);
                    if (std::isfinite(magnitude) && magnitude > 0.5f) {
                        velocity.x *= brakeOut.speedScale;
                        velocity.y *= brakeOut.speedScale;
                        velocity.z *= brakeOut.speedScale;
                        ENTITY::SET_ENTITY_VELOCITY(vehicle, velocity);
                    }
                }

                if (brakeOut.pulseHandbrake) {
                    VEHICLE::SET_VEHICLE_HANDBRAKE(vehicle, TRUE);
                    g_brakeHandbrakePulsed = true;
                } else if (g_brakeHandbrakePulsed && !assistInput.handbrake) {
                    VEHICLE::SET_VEHICLE_HANDBRAKE(vehicle, FALSE);
                    g_brakeHandbrakePulsed = false;
                }
            } else if (g_brakeApplied && g_brakeVehicle == vehicle) {
                vh::invoke<void>(0xA1F1DEE0AEDBD5CFull, vehicle, 0.0f);
                g_brakeApplied = false;
                if (g_brakeHandbrakePulsed) {
                    VEHICLE::SET_VEHICLE_HANDBRAKE(vehicle, FALSE);
                    g_brakeHandbrakePulsed = false;
                }
            }

            if (!(g_lastAssistVehicle == vehicle)) {
                if (g_brakeApplied && g_lastAssistVehicle.valid()) {
                    // The brake is applied to the previous car, not the new one.
                    vh::invoke<void>(0xA1F1DEE0AEDBD5CFull, g_lastAssistVehicle,
                                     0.0f);
                    g_brakeApplied = false;
                    g_brakeVehicle = Entity{};
                }
                if (g_lastAssistVehicle.valid())
                    VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(
                        g_lastAssistVehicle, 1.0f);
                g_lastAssistVehicle = vehicle;
                g_powerCutActive = false;
                g_powerCutVehicle = Entity{};
                g_smoothedPowerScale = 1.0f;
            }
        } else if (g_lastAssistVehicle.valid()) {
            if (g_brakeApplied && g_brakeVehicle == g_lastAssistVehicle)
                vh::invoke<void>(0xA1F1DEE0AEDBD5CFull, g_lastAssistVehicle, 0.0f);
            if (g_brakeHandbrakePulsed) {
                VEHICLE::SET_VEHICLE_HANDBRAKE(g_lastAssistVehicle, FALSE);
                g_brakeHandbrakePulsed = false;
            }
            g_brakeApplied = false;
            g_brakeVehicle = Entity{};
            VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(g_lastAssistVehicle, 1.0f);
            g_lastAssistVehicle = Entity{};
            g_powerCutActive = false;
            g_powerCutVehicle = Entity{};
            g_smoothedPowerScale = 1.0f;
        }

        if (g_launchOverrideVehicle.valid() &&
            (!seated || !vehicle.valid() ||
             (launch.state != drivingoverhaul::LaunchState::Armed &&
              launch.state != drivingoverhaul::LaunchState::Holding &&
              launch.state != drivingoverhaul::LaunchState::Launched))) {
            setVehicleControlOverride(g_launchOverrideVehicle, false);
            g_launchOverrideVehicle = Entity{};
        }

        if (g_notify.exchange(false, std::memory_order_relaxed)) {
            const int current = g_mode.load(std::memory_order_relaxed);
            if (current == kModeManual) {
                // Name the pad shifts only when they are actually bound: an
                // "RB/LB" hint on a controller with both set to Off is a lie.
                const int upPad = g_upshiftPad.load(std::memory_order_relaxed);
                const int downPad = g_downshiftPad.load(std::memory_order_relaxed);
                char text[160];
                if (drivingoverhaul::padButtonMask(upPad) != 0 &&
                    drivingoverhaul::padButtonMask(downPad) != 0) {
                    std::snprintf(text, sizeof(text),
                                  "Driving Overhaul: Manual (PageUp/PageDown, %s/%s)",
                                  drivingoverhaul::padButtonName(upPad),
                                  drivingoverhaul::padButtonName(downPad));
                } else {
                    std::snprintf(text, sizeof(text),
                                  "Driving Overhaul: Manual (PageUp/PageDown)");
                }
                notify(text);
            } else {
                notify(current == kModeSport ? "Driving Overhaul: Sport"
                                                       : "Driving Overhaul: Normal");
            }
        }

        if (g_hudNotify.exchange(false, std::memory_order_relaxed))
            notify(g_showHud.load(std::memory_order_relaxed)
                                 ? "Driving Overhaul: HUD on"
                                 : "Driving Overhaul: HUD off");

        if (g_manualRefused.exchange(false, std::memory_order_relaxed))
            notify("Driving Overhaul: downshift refused (over-rev)");

        if (g_menuOpen.load(std::memory_order_relaxed)) {
            blockGameKey(VK_UP);
            blockGameKey(VK_DOWN);
            blockGameKey(VK_LEFT);
            blockGameKey(VK_RIGHT);
            blockGameKey(VK_RETURN);
            blockGameKey(VK_BACK);
            blockGameKey(VK_ESCAPE);
            blockGameKey(VK_F11);
            handleMenuPad(pad, seated);
            drawMenu();
        }

        // Dev mode owns the arrows while it is up, or the camera and the
        // steering would move with every lamp nudge.
        if (g_devMode.load(std::memory_order_relaxed) &&
            g_inVehicle.load(std::memory_order_relaxed) &&
            !g_menuOpen.load(std::memory_order_relaxed)) {
            blockGameKey(VK_LEFT);
            blockGameKey(VK_RIGHT);
            blockGameKey(VK_UP);
            blockGameKey(VK_DOWN);
            blockGameKey(VK_OEM_MINUS);
            blockGameKey(VK_OEM_PLUS);
            blockGameKey(VK_OEM_COMMA);
            blockGameKey(VK_OEM_PERIOD);
        }

        drawHud();
        drawDevHud();

        WAIT(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        GetModuleFileNameA(module, g_iniPath, MAX_PATH);
        char* slash = std::strrchr(g_iniPath, '\\');
        if (slash != nullptr)
            std::snprintf(slash + 1, MAX_PATH - static_cast<int>(slash + 1 - g_iniPath),
                          "DrivingOverhaul.ini");
        const std::string iniPath(g_iniPath);
        const std::size_t separator = iniPath.find_last_of("\\/");
        if (separator != std::string::npos)
            g_telemetryPath = iniPath.substr(0, separator + 1) +
                              "DrivingOverhaul-telemetry.csv";
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
        // Added in a later ViceHook than some players run; without it the
        // plugin still works and the script loop saves the INI.
        using UnloadFn = void (*)(HMODULE, void (*)());
        const UnloadFn unload = viceHookExport<UnloadFn>("unloadHandlerRegister");
        if (unload != nullptr) {
            unload(module, onUnload);
        } else {
            logLine("Driving Overhaul: this ViceHook has no "
                    "unloadHandlerRegister; settings save from the script loop");
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
        saveConfig();
        closeTelemetry();
        removeHook();
    }
    return TRUE;
}
