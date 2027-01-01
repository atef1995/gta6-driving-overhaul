#include "config.h"

#include "assists.h"
#include "camera_profiles.h"
#include "hud_layout.h"
#include "natives.h"  // logLine
#include "pad_buttons.h"
#include "plugin_state.h"
#include "policy.h"
#include "settings.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// One row per persisted setting drives load, save, reset and every clamp, so a
// new setting is one line here instead of four edits in three functions. What the
// table cannot express - a shift window with width, keys that must stay distinct,
// pad buttons that must not collide, a retired style - is checked once after the
// load, in validateLoadedSettings().
namespace drivingoverhaul {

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
    {kSlotNeedle1, kStyleAmg2, {-0.002f, 0.010f, 1.00f}},
    {kSlotTc, kStyleAmg2, {-0.008f, -0.008f, 1.00f}},
    {kSlotSc, kStyleAmg2, {-0.008f, -0.008f, 1.00f}},
    {kSlotClock, kStyleAmg2, {0.018f, -0.024f, 1.14f}},
    {kSlotSpeed, kStyleAmg2, {0.000f, 0.016f, 1.06f}},
    {kSlotBrake, kStyleAmg2, {-0.004f, 0.004f, 0.74f}},
    // Check-engine light, tuned in game with the dev editor: the base anchors are
    // the best guess from each layout's lamp row, and these are where the driver
    // actually wanted the lamp on each style. Styles the driver left alone (Bar,
    // Gauge, AMG2) keep the anchor itself, i.e. a zero offset.
    {kSlotEngine, kStyleImage, {-0.020f, -0.036f, 0.96f}},
    {kSlotEngine, kStyleCluster, {0.064f, -0.084f, 1.28f}},
    {kSlotEngine, kStyleTwin, {0.100f, -0.030f, 1.36f}},
    {kSlotEngine, kStyleAmg, {0.038f, -0.016f, 0.74f}},
    // TT cluster: tuned in game against this artwork, so a fresh INI and Reset
    // defaults land where the driver put each readout instead of on the anchor.
    {kSlotSpeed, kStyleAudi, {0.046f, 0.030f, 0.54f}},
    {kSlotGear, kStyleAudi, {0.004f, -0.038f, 2.90f}},
    {kSlotClock, kStyleAudi, {-0.130f, -0.002f, 1.00f}},
    {kSlotFuel, kStyleAudi, {-0.006f, 0.004f, 1.40f, -34.5f}},
    {kSlotNeedle1, kStyleAudi, {0.000f, -0.002f, 1.00f}},
    {kSlotEngine, kStyleAudi, {0.142f, -0.004f, 2.14f}},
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
        "tc",      "sc",      "gear",    "clock", "speed", "p",
        "needle1", "needle2", "needle3", "fuel",  "engine"};
    return slot >= 0 && slot < kSlotCount ? kNames[slot] : "tc";
}

int devSlotFromName(const std::string& name) {
    for (int slot = 0; slot < kSlotCount; ++slot) {
        if (name == devSlotName(slot))
            return slot;
    }
    return -1;
}

// How many needles the style actually draws; the editor only offers those.
// Only the picture styles draw these lamps; Bar and Gauge lay their
// chips out against their own panel.
// The slot the editor would move, or nullptr when this style has no such
// readout, which is also how the editor decides what T can select.
// One name per style index; the draw dispatch and this list are the only two
// places a style has to be added.
// The game's own clock, formatted the way the HUD's locale asks for. Shared by
// every style that prints a clock so they cannot disagree.
// Steps to the next (or previous) style that still exists, so a retired index
// can never be selected from the menu.

// Fuel and coolant: negative means the game did not give us a reading, in which
// case the needle is left off rather than parked at a made-up value.
float readFloat(const std::string& text, float fallback) {
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    return end != text.c_str() ? value : fallback;
}

// The INI schema: one row per persisted value. Load, save, reset and the clamp
// all walk this table, so a new setting is one row instead of four edits across
// three functions - the drift that once rewrote hud_style on every restart.
// The rows are grouped the way the F11 menu groups them (Drive, Assists, Brakes,
// Display, Controls, System), so the file reads in the same order as the panel
// and a value can be found by looking where the menu would put it.
const drivingoverhaul::SettingDescriptor kSettingsTable[] = {
    // Drive: the gearbox itself.
    drivingoverhaul::integerSetting("drive_mode", &g_mode, kModeNormal, 0, 2),
    drivingoverhaul::numberSetting("min_rpm", &g_minRpm,
                                   drivingoverhaul::kDefaultConfig.minRpm,
                                   0.10f, 0.90f),
    drivingoverhaul::numberSetting("max_rpm", &g_maxRpm,
                                   drivingoverhaul::kDefaultConfig.maxRpm,
                                   0.20f, 0.95f),
    drivingoverhaul::numberSetting(
        "throttle_floor", &g_throttleFloor,
        drivingoverhaul::kDefaultConfig.throttleFloor, 0.0f, 0.50f),
    drivingoverhaul::boolSetting("hold_first_gear", &g_holdFirstGear,
                                 drivingoverhaul::kDefaultConfig.holdFirstGear),
    // Assists: each assist with its own tuning, then launch control.
    drivingoverhaul::integerSetting(
        "tc_mode", &g_tcMode,
        static_cast<int>(drivingoverhaul::AssistMode::Normal), 0,
        static_cast<int>(drivingoverhaul::AssistMode::Off)),
    drivingoverhaul::numberSetting("tc_slip_trigger", &g_tcSlipTrigger, 0.05f,
                                   0.05f, 0.50f),
    drivingoverhaul::numberSetting("tc_cut_normal", &g_tcCutNormal, 0.25f,
                                   0.05f, 0.90f),
    drivingoverhaul::numberSetting("tc_cut_sport", &g_tcCutSport, 0.60f, 0.05f,
                                   0.90f),
    drivingoverhaul::integerSetting(
        "sc_mode", &g_scMode,
        static_cast<int>(drivingoverhaul::AssistMode::Normal), 0,
        static_cast<int>(drivingoverhaul::AssistMode::Off)),
    drivingoverhaul::numberSetting("sc_slip_normal", &g_scSlipNormal, 5.0f,
                                   2.0f, 20.0f),
    drivingoverhaul::numberSetting("sc_slip_sport", &g_scSlipSport, 9.0f, 2.0f,
                                   20.0f),
    drivingoverhaul::boolSetting("launch_control", &g_launchEnabled, false),
    drivingoverhaul::numberSetting("launch_rpm", &g_launchRpm, 0.60f, 0.20f,
                                   0.90f),
    drivingoverhaul::numberSetting("launch_grip", &g_launchGrip, 0.45f, 0.10f,
                                   1.00f),
    // Brakes.
    drivingoverhaul::numberSetting("brake_strength", &g_brakeStrength, 1.0f,
                                   0.50f, 3.00f),
    drivingoverhaul::numberSetting("brake_bias", &g_brakeBias, 0.0f, -1.00f,
                                   1.00f),
    drivingoverhaul::boolSetting("brake_boost", &g_brakeBoost, true),
    // Display: what the HUD draws and where.
    drivingoverhaul::boolSetting("show_hud", &g_showHud, true),
    drivingoverhaul::integerSetting("hud_style", &g_hudStyle, kStyleTwin, 0,
                                    kHudStyleCount - 1),
    drivingoverhaul::integerSetting("speed_unit", &g_speedUnit, 0, 0, 2),
    drivingoverhaul::numberSetting("twin_scale", &g_twinScale, 0.75f, 0.50f,
                                   1.50f),
    drivingoverhaul::integerSetting("twin_corner", &g_twinCorner, 0, 0, 3),
    drivingoverhaul::textSetting("dial_image", g_dialImagePath,
                                 sizeof(g_dialImagePath), "dial_m5.png"),
    drivingoverhaul::textSetting("cluster_image", g_clusterImagePath,
                                 sizeof(g_clusterImagePath),
                                 "dial_cluster.png"),
    drivingoverhaul::textSetting("tacho_image", g_tachoImagePath,
                                 sizeof(g_tachoImagePath), "dial_tacho.png"),
    drivingoverhaul::textSetting("amg_image", g_amgImagePath,
                                 sizeof(g_amgImagePath), "dial_amg.png"),
    drivingoverhaul::textSetting("amg2_image", g_amg2ImagePath,
                                 sizeof(g_amg2ImagePath), "dial_amg2.png"),
    // Controls: every key first, then every pad button.
    drivingoverhaul::integerSetting("upshift_key", &g_upshiftKey, VK_PRIOR, 0,
                                    0xFF),
    drivingoverhaul::integerSetting("downshift_key", &g_downshiftKey, VK_NEXT,
                                    0, 0xFF),
    drivingoverhaul::integerSetting("hud_key", &g_hudKey, VK_F9, 0, 0xFF),
    drivingoverhaul::integerSetting("hood_cam_key", &g_hoodCamKey, VK_F10, 0,
                                    0xFF),
    drivingoverhaul::integerSetting("seat_cam_key", &g_seatCamKey, VK_F8, 0,
                                    0xFF),
    drivingoverhaul::integerSetting("interior_cam_key", &g_interiorCamKey,
                                    VK_F5, 0, 0xFF),
    drivingoverhaul::integerSetting("view_mode_key", &g_viewModeKey, VK_F6, 0,
                                    0xFF),
    drivingoverhaul::integerSetting("follow_cam_key", &g_followCamKey, VK_F3, 0,
                                    0xFF),
    drivingoverhaul::integerSetting(
        "follow_distance", &g_followDistance,
        drivingoverhaul::kFollowNormal, 0,
        drivingoverhaul::kFollowDistanceCount - 1),
    drivingoverhaul::integerSetting("mode_button", &g_modeButton,
                                    drivingoverhaul::kPadButtonDefaultMode, 0,
                                    drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::integerSetting("tc_button", &g_tcButton,
                                    drivingoverhaul::kPadButtonDefaultTc, 0,
                                    drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::integerSetting("sc_button", &g_scButton,
                                    drivingoverhaul::kPadButtonDefaultSc, 0,
                                    drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::integerSetting("upshift_pad", &g_upshiftPad,
                                    drivingoverhaul::kPadButtonDefaultShiftUp,
                                    0, drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::integerSetting("downshift_pad", &g_downshiftPad,
                                    drivingoverhaul::kPadButtonDefaultShiftDown,
                                    0, drivingoverhaul::kPadButtonCount - 1),
    drivingoverhaul::boolSetting("lock_assist_buttons", &g_lockAssistButtons,
                                 false),
    // System: logging, the dev overlay and the camera offsets it tunes.
    drivingoverhaul::boolSetting("telemetry_log", &g_telemetryEnabled, false),
    drivingoverhaul::boolSetting("timing_log", &g_timingLog, false),
    drivingoverhaul::boolSetting("dev_mode", &g_devMode, false),
    drivingoverhaul::boolSetting("cluster_probe", &g_clusterProbe, false),
    drivingoverhaul::numberSetting("hood_offset_forward", &g_hoodOffsetForward,
                                   0.05f, -1.0f, 3.0f),
    drivingoverhaul::numberSetting("hood_offset_side", &g_hoodOffsetSide, 0.0f,
                                   -1.0f, 1.0f),
    drivingoverhaul::numberSetting("hood_offset_up", &g_hoodOffsetUp, 0.15f,
                                   -0.5f, 1.5f),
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
    std::snprintf(
        message, sizeof(message),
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
    // cam_hood_<model> / cam_seat_<model>: the placement saved for one vehicle
    // model. A malformed line is ignored, so a hand edit cannot invent a car.
    drivingoverhaul::CameraKind kind = drivingoverhaul::kCameraHood;
    std::uint32_t model = 0;
    if (drivingoverhaul::parseCameraKey(key, kind, model)) {
        drivingoverhaul::CameraOffsets offsets{};
        if (drivingoverhaul::parseCameraOffsets(value, offsets))
            drivingoverhaul::setCameraOffsets(g_cameraBook, model, kind, offsets);
        return;
    }

    const std::string name(key);
    if (name.compare(0, 4, "dev_") != 0)
        return;

    const std::string::size_type first = name.find('_', 4);
    const std::string::size_type second = first == std::string::npos
                                              ? std::string::npos
                                              : name.find('_', first + 1);
    if (second == std::string::npos)
        return;

    const int slot = devSlotFromName(name.substr(4, first - 4));
    const char axis = name[first + 1];
    char* end = nullptr;
    const long parsedStyle = std::strtol(name.c_str() + second + 1, &end, 10);
    const int style =
        end != name.c_str() + second + 1 ? static_cast<int>(parsedStyle) : -1;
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
    int seatCamKey = g_seatCamKey.load();
    int interiorCamKey = g_interiorCamKey.load();
    int viewModeKey = g_viewModeKey.load();
    int followCamKey = g_followCamKey.load();
    if (reservedActionKey(hoodCamKey) || hoodCamKey == hudKey ||
        hoodCamKey == seatCamKey)
        hoodCamKey = VK_F10;
    if (reservedActionKey(seatCamKey) || seatCamKey == hudKey ||
        seatCamKey == hoodCamKey)
        seatCamKey = VK_F8;
    if (reservedActionKey(hudKey) || hoodCamKey == hudKey ||
        hudKey == seatCamKey)
        hudKey = VK_F9;
    g_hoodCamKey.store(hoodCamKey);
    g_hudKey.store(hudKey);
    g_seatCamKey.store(seatCamKey);
    // The two camera keys and the view-mode key must not collide with each other
    // or with the HUD and bonnet keys, or one press does two things.
    const auto clashes = [&](int key, int mine) {
        return key == hudKey || key == hoodCamKey || key == seatCamKey ||
               (mine != interiorCamKey && key == interiorCamKey) ||
               (mine != viewModeKey && key == viewModeKey);
    };
    if (reservedActionKey(interiorCamKey) || clashes(interiorCamKey, interiorCamKey))
        interiorCamKey = VK_F5;
    if (reservedActionKey(viewModeKey) || clashes(viewModeKey, viewModeKey))
        viewModeKey = VK_F6;
    g_interiorCamKey.store(interiorCamKey);
    g_viewModeKey.store(viewModeKey);
    if (reservedActionKey(followCamKey) || followCamKey == hudKey ||
        followCamKey == hoodCamKey || followCamKey == seatCamKey ||
        followCamKey == interiorCamKey || followCamKey == viewModeKey)
        followCamKey = VK_F3;
    g_followCamKey.store(followCamKey);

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

// The saved camera placements, one line per model and camera. Only models with
// something saved are written, so a fresh install still writes none of these.
std::string cameraProfileLines() {
    std::string lines;
    char line[96] = {};
    for (int i = 0; i < g_cameraBook.count; ++i) {
        const drivingoverhaul::CameraProfile& profile = g_cameraBook.items[i];
        for (int kind = 0; kind < drivingoverhaul::kCameraKindCount; ++kind) {
            if (!profile.has[kind])
                continue;
            char numbers[48] = {};
            drivingoverhaul::formatCameraOffsets(numbers, sizeof(numbers),
                                                 profile.offsets[kind]);
            std::snprintf(line, sizeof(line), "cam_%s_0x%08X=%s\n",
                          drivingoverhaul::cameraKindName(
                              static_cast<drivingoverhaul::CameraKind>(kind)),
                          profile.model, numbers);
            lines += line;
        }
    }
    return lines;
}

// Both families of keys the table does not own, in one file write.
std::string extraConfigLines() {
    return devPlacementLines() + cameraProfileLines();
}

void saveConfig() {
    if (g_iniPath[0] == '\0' || !g_configLoaded.load(std::memory_order_relaxed))
        return;
    drivingoverhaul::saveSettings(kSettings, g_iniPath, extraConfigLines);
}

}  // namespace drivingoverhaul
