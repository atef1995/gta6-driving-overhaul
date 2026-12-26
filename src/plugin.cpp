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
#include "hud_text.h"
#include "settings.h"
#include "hud_draw.h"
#include "hud_layout.h"
#include "plugin_state.h"
#include "hud_styles.h"
#include "menu.h"
#include "vicehook_exports.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>


// Resolved by name later on: a loader without showNotification must not stop
// the plugin from importing at all (Windows error 127).
void notify(const char* text);

// The overlay primitives live in src/hud_draw.cpp; these declarations keep the
// call sites in this file reading as they always have.
using drivingoverhaul::cachedTexture;
using drivingoverhaul::DrawLineFn;
using drivingoverhaul::DrawPolyFn;
using drivingoverhaul::DrawTextFontFn;
using drivingoverhaul::drawArcFill;
using drivingoverhaul::drawAssistChip;
using drivingoverhaul::drawGaugeNeedle;
using drivingoverhaul::drawLineProc;
using drivingoverhaul::drawNeedleHub;
using drivingoverhaul::drawNeedlePoly;
using drivingoverhaul::drawPolyProc;
using drivingoverhaul::drawStyledText;
using drivingoverhaul::drawTextFontProc;
using drivingoverhaul::drawTinyChip;
using drivingoverhaul::hudAnchor;
using drivingoverhaul::logStyleState;
using drivingoverhaul::drawHud;
using drivingoverhaul::activateMenuItem;
using drivingoverhaul::adjustMenuItem;
using drivingoverhaul::changeMenuTab;
using drivingoverhaul::currentMenuItem;
using drivingoverhaul::drawMenu;
using drivingoverhaul::handleMenuPad;
using drivingoverhaul::handleMenuPadToggle;
using drivingoverhaul::moveMenuSelection;
using drivingoverhaul::pageItemAt;
using drivingoverhaul::HudAnchor;
using drivingoverhaul::assistColour;
using drivingoverhaul::assistShortName;
using drivingoverhaul::viceHookExport;

constexpr uintptr_t kGearboxUpdateRva = 0x5199c60;
constexpr uint32_t kGameTimestamp = 1794606036u;

constexpr int kEngagedOffset = 0xc4;
constexpr int kWantedOffset = 0xcc;
constexpr int kHighestOffset = 0xd8;
constexpr int kFirstOffset = 0xe8;

constexpr uint32_t kNeeded = 20;
constexpr int kMaxCandidates = 256;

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

// Set every frame by the assist block, read by the HUD: true while traction
// control is cutting power / stability control is trimming it.
// Learned per-gear grip ratios for the rpm/speed wheelspin detector.
drivingoverhaul::SlipRatioState g_slipState{};


std::atomic<bool> g_hoodCamRequest{false};
bool g_hoodCamActive = false;
int g_hoodCam = -1;
Entity g_hoodCamVehicle{};

// Logs every candidate fuel/coolant/indicator field name once a second, so one
// drive shows which of them this build actually answers.
std::atomic<bool> g_updateStarted{false};
std::atomic<bool> g_updateNotified{false};

std::ofstream g_telemetryFile;
std::string g_telemetryPath;
std::uint64_t g_lastTelemetryWrite = 0;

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
// Which readout the dev-mode editor moves is kEditTc..kEditCount in hud_layout.h.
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

// One name per style index; the draw dispatch and this list are the only two
// places a style has to be added.
// The game's own clock, formatted the way the HUD's locale asks for. Shared by
// every style that prints a clock so they cannot disagree.
// Steps to the next (or previous) style that still exists, so a retired index
// can never be selected from the menu.
// Fuel and coolant: negative means the game did not give us a reading, in which
// case the needle is left off rather than parked at a made-up value.
std::atomic<float> g_coolantC{-1000.0f};  // Celsius
Entity g_launchOverrideVehicle{};
// Locks the TC/SC pad shortcuts so a long drive cannot change them by accident.
// Off by default: the player asked for the shortcuts, so they work until they say
// otherwise. The menu rows keep working either way.
  // 1.0 = stock
      // 0 = stock, -1 rear, +1 front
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

float readFloat(const std::string& text, float fallback) {
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    return end != text.c_str() ? value : fallback;
}

// The INI schema: one row per persisted value. Load, save, reset and the clamp
// all walk this table, so a new setting is one row instead of four edits across
// three functions - the drift that once rewrote hud_style on every restart.
const drivingoverhaul::SettingDescriptor kSettingsTable[] = {
    drivingoverhaul::numberSetting("min_rpm", &g_minRpm,
                                   drivingoverhaul::kDefaultConfig.minRpm, 0.10f,
                                   0.90f),
    drivingoverhaul::numberSetting("max_rpm", &g_maxRpm,
                                   drivingoverhaul::kDefaultConfig.maxRpm, 0.20f,
                                   0.95f),
    drivingoverhaul::integerSetting("drive_mode", &g_mode, kModeNormal, 0, 2),
    drivingoverhaul::numberSetting("throttle_floor", &g_throttleFloor,
                                   drivingoverhaul::kDefaultConfig.throttleFloor,
                                   0.0f, 0.50f),
    drivingoverhaul::boolSetting("hold_first_gear", &g_holdFirstGear,
                                 drivingoverhaul::kDefaultConfig.holdFirstGear),
    drivingoverhaul::integerSetting("upshift_key", &g_upshiftKey, VK_PRIOR, 0,
                                    0xFF),
    drivingoverhaul::integerSetting("downshift_key", &g_downshiftKey, VK_NEXT, 0,
                                    0xFF),
    drivingoverhaul::boolSetting("show_hud", &g_showHud, true),
    drivingoverhaul::integerSetting(
        "tc_mode", &g_tcMode,
        static_cast<int>(drivingoverhaul::AssistMode::Normal), 0,
        static_cast<int>(drivingoverhaul::AssistMode::Off)),
    drivingoverhaul::integerSetting(
        "sc_mode", &g_scMode,
        static_cast<int>(drivingoverhaul::AssistMode::Normal), 0,
        static_cast<int>(drivingoverhaul::AssistMode::Off)),
    drivingoverhaul::numberSetting("tc_cut_normal", &g_tcCutNormal, 0.25f, 0.05f,
                                   0.90f),
    drivingoverhaul::numberSetting("tc_cut_sport", &g_tcCutSport, 0.60f, 0.05f,
                                   0.90f),
    drivingoverhaul::numberSetting("sc_slip_normal", &g_scSlipNormal, 5.0f, 2.0f,
                                   20.0f),
    drivingoverhaul::numberSetting("sc_slip_sport", &g_scSlipSport, 9.0f, 2.0f,
                                   20.0f),
    drivingoverhaul::integerSetting("hud_style", &g_hudStyle, kStyleTwin, 0,
                                    kHudStyleCount - 1),
    drivingoverhaul::textSetting("dial_image", g_dialImagePath,
                                 sizeof(g_dialImagePath), "dial_m5.png"),
    drivingoverhaul::textSetting("cluster_image", g_clusterImagePath,
                                 sizeof(g_clusterImagePath), "dial_cluster.png"),
    drivingoverhaul::textSetting("tacho_image", g_tachoImagePath,
                                 sizeof(g_tachoImagePath), "dial_tacho.png"),
    drivingoverhaul::textSetting("amg_image", g_amgImagePath,
                                 sizeof(g_amgImagePath), "dial_amg.png"),
    drivingoverhaul::textSetting("amg2_image", g_amg2ImagePath,
                                 sizeof(g_amg2ImagePath), "dial_amg2.png"),
    drivingoverhaul::integerSetting("speed_unit", &g_speedUnit, 0, 0, 2),
    drivingoverhaul::numberSetting("twin_scale", &g_twinScale, 0.75f, 0.50f,
                                   1.50f),
    drivingoverhaul::integerSetting("twin_corner", &g_twinCorner, 0, 0, 3),
    drivingoverhaul::integerSetting("hood_cam_key", &g_hoodCamKey, VK_F10, 0,
                                    0xFF),
    drivingoverhaul::integerSetting("hud_key", &g_hudKey, VK_F9, 0, 0xFF),
    drivingoverhaul::boolSetting("dev_mode", &g_devMode, false),
    drivingoverhaul::boolSetting("cluster_probe", &g_clusterProbe, false),
    drivingoverhaul::numberSetting("hood_offset_forward", &g_hoodOffsetForward,
                                   0.05f, -1.0f, 3.0f),
    drivingoverhaul::numberSetting("hood_offset_side", &g_hoodOffsetSide, 0.0f,
                                   -1.0f, 1.0f),
    drivingoverhaul::numberSetting("hood_offset_up", &g_hoodOffsetUp, 0.15f,
                                   -0.5f, 1.5f),
    drivingoverhaul::boolSetting("telemetry_log", &g_telemetryEnabled, false),
    drivingoverhaul::boolSetting("launch_control", &g_launchEnabled, false),
    drivingoverhaul::numberSetting("launch_rpm", &g_launchRpm, 0.60f, 0.40f,
                                   0.90f),
    drivingoverhaul::numberSetting("brake_strength", &g_brakeStrength, 1.0f,
                                   0.50f, 3.00f),
    drivingoverhaul::numberSetting("brake_bias", &g_brakeBias, 0.0f, -1.00f,
                                   1.00f),
    drivingoverhaul::integerSetting("mode_button", &g_modeButton,
                                    drivingoverhaul::kPadButtonDefaultMode, 0,
                                    drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::boolSetting("lock_assist_buttons", &g_lockAssistButtons,
                                 false),
    drivingoverhaul::integerSetting("tc_button", &g_tcButton,
                                    drivingoverhaul::kPadButtonDefaultTc, 0,
                                    drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::integerSetting("sc_button", &g_scButton,
                                    drivingoverhaul::kPadButtonDefaultSc, 0,
                                    drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::integerSetting("upshift_pad", &g_upshiftPad,
                                    drivingoverhaul::kPadButtonDefaultShiftUp, 0,
                                    drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::integerSetting("downshift_pad", &g_downshiftPad,
                                    drivingoverhaul::kPadButtonDefaultShiftDown,
                                    0, drivingoverhaul::kPadButtonCount - 1),
};
constexpr int kSettingsCount =
    static_cast<int>(sizeof(kSettingsTable) / sizeof(kSettingsTable[0]));
const drivingoverhaul::SettingTable kSettings{kSettingsTable, kSettingsCount};

void resetConfig() {
    drivingoverhaul::resetSettings(kSettings);
    applyDevPlacementDefaults();
    g_lampEditTarget.store(kEditTc);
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

// Keys the table does not own: the dev-mode placement overrides, one per
// readout per axis per style (dev_<slot>_<x|y|s|r>_<style>). They describe a
// per-slot array rather than a single value, so they stay outside the schema.
void onUnknownSettingKey(const char* key, const char* value) {
    const std::string name(key);
    if (name.compare(0, 4, "dev_") != 0)
        return;

    const std::string::size_type first = name.find('_', 4);
    const std::string::size_type second =
        first == std::string::npos ? std::string::npos : name.find('_', first + 1);
    if (second == std::string::npos)
        return;

    const int slot = devSlotFromName(name.substr(4, first - 4));
    const char axis = name[first + 1];
    const int style = std::atoi(name.c_str() + second + 1);
    if (slot < 0 || style < 0 || style >= kHudStyleCount ||
        (axis != 'x' && axis != 'y' && axis != 's' && axis != 'r'))
        return;

    Placement& place = g_devOffset[slot][style];
    float current = place.x;
    if (axis == 'y')
        current = place.y;
    else if (axis == 's')
        current = place.size;
    else if (axis == 'r')
        current = place.rot;

    const float parsed = readFloat(value, current);
    if (axis == 'x')
        place.x = clampValue(parsed, -0.25f, 0.25f);
    else if (axis == 'y')
        place.y = clampValue(parsed, -0.25f, 0.25f);
    else if (axis == 's')
        place.size = clampValue(parsed, 0.40f, 3.00f);
    else
        place.rot = clampValue(parsed, -180.0f, 180.0f);
}

// The tuned placements, appended after the schema's own keys. Only slots that
// were actually moved are written, so a fresh install writes none.
std::string devPlacementLines() {
    std::string lines;
    char line[96] = {};
    for (int slot = 0; slot < kSlotCount; ++slot) {
        for (int style = 0; style < kHudStyleCount; ++style) {
            const Placement& place = g_devOffset[slot][style];
            const Placement base = devPlacementDefault(slot, style);
            if (std::fabs(place.x - base.x) < 0.0005f &&
                std::fabs(place.y - base.y) < 0.0005f &&
                std::fabs(place.size - base.size) < 0.005f &&
                std::fabs(place.rot - base.rot) < 0.25f)
                continue;
            std::snprintf(line, sizeof(line), "dev_%s_x_%d=%.6g\n",
                          devSlotName(slot), style, place.x);
            lines += line;
            std::snprintf(line, sizeof(line), "dev_%s_y_%d=%.6g\n",
                          devSlotName(slot), style, place.y);
            lines += line;
            std::snprintf(line, sizeof(line), "dev_%s_s_%d=%.6g\n",
                          devSlotName(slot), style, place.size);
            lines += line;
            std::snprintf(line, sizeof(line), "dev_%s_r_%d=%.6g\n",
                          devSlotName(slot), style, place.rot);
            lines += line;
        }
    }
    return lines;
}

// Rules that are not a per-value clamp: the shift window needs width, the two
// hotkeys must stay distinct and clear of the menu's own keys, the pad buttons
// must not collide, and hud_style has to name a style that still exists.
void validateLoadedSettings() {
    float minRpm = g_minRpm.load();
    float maxRpm = g_maxRpm.load();
    if (maxRpm < minRpm + 0.05f)
        maxRpm = minRpm + 0.05f;
    if (maxRpm > 0.95f) {
        maxRpm = 0.95f;
        minRpm = maxRpm - 0.05f;
    }
    g_minRpm.store(minRpm);
    g_maxRpm.store(maxRpm);

    int hoodCamKey = g_hoodCamKey.load();
    int hudKey = g_hudKey.load();
    if (reservedActionKey(hoodCamKey) || hoodCamKey == hudKey)
        hoodCamKey = VK_F10;
    if (reservedActionKey(hudKey) || hoodCamKey == hudKey)
        hudKey = VK_F9;
    g_hoodCamKey.store(hoodCamKey);
    g_hudKey.store(hudKey);

    if (!hudStyleExists(g_hudStyle.load()))
        g_hudStyle.store(0);

    int bindings[5] = {g_modeButton.load(), g_tcButton.load(),
                       g_scButton.load(), g_upshiftPad.load(),
                       g_downshiftPad.load()};
    if (resolvePadBindings(bindings)) {
        g_modeButton.store(bindings[0]);
        g_tcButton.store(bindings[1]);
        g_scButton.store(bindings[2]);
        g_upshiftPad.store(bindings[3]);
        g_downshiftPad.store(bindings[4]);
        g_configDirty.store(true);
    }
}

void loadConfig() {
    // A mis-built schema is a programming error, so it is reported once instead
    // of showing up later as a setting that never loads.
    static bool loggedSchema = false;
    if (!loggedSchema) {
        loggedSchema = true;
        std::string why;
        if (!drivingoverhaul::settingsTableValid(kSettings, &why)) {
            const std::string message =
                "Driving Overhaul: settings table invalid: " + why;
            logLine(message.c_str());
        }
    }

    applyDevPlacementDefaults();
    if (g_iniPath[0] == '\0')
        return;
    if (!drivingoverhaul::loadSettings(kSettings, g_iniPath,
                                       onUnknownSettingKey))
        return;

    validateLoadedSettings();
    g_manualGear.store(-1);
}

void saveConfig() {
    if (g_iniPath[0] == '\0' ||
        !g_configLoaded.load(std::memory_order_relaxed))
        return;
    drivingoverhaul::saveSettings(kSettings, g_iniPath, devPlacementLines);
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

// What Enter does on a row. The keyboard handler and the pad's RB+A both land
// here, so the two input paths cannot disagree about what a row means.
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

// The selection is an absolute index within the tab; the scroll offset only
// decides which rows are drawn. Called after every index or tab change, so the
// window follows the selection in both directions and never runs past the end.
// B+A opens and closes the menu, so it never needs the keyboard. B and A are the
// two face buttons ViceHook can keep from the game, so the combo is silent: no
// jump, no weapon. Fired on the A rising edge with B held.
// Menu control on the pad. While the menu is open the game loses the d-pad and
// A/B every frame (a blockGameInput call lapses on its own), so those presses
// steer the menu only: the d-pad selects a row and changes its value, RB+X
// activates it the way Enter does on the keyboard. Buttons are edge triggered,
// so holding one does not repeat. RB + d-pad right is ViceMenu's own combo and
// still opens ViceMenu on the way through; everything else lands here.
// Toast when the loader has it, log line when it does not, so a message never
// disappears silently. Statically importing showNotification would abort the
// load with Windows error 127 on any ViceHook that predates it.
// ViceHook 0.16+ drawing: real lines and polygons, so the gauge does not have
// to be approximated with axis-aligned rectangles. Resolved dynamically: an
// older loader simply has none and the gauge falls back to the circular style.
// Needle gauge drawn with ViceHook's line and polygon calls (0.16+): a real
// annulus for the ring, real ticks, a real needle. On an older loader the calls
// are missing and the circular style stands in.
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
