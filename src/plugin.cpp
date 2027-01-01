#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "game_state.h"
#include "MinHook.h"
#include "policy.h"
#include "assists.h"
#include "hood_camera.h"
#include "update.h"
#include "telemetry.h"
#include "launch_control.h"
#include "launch_run.h"
#include "brakes.h"
#include "brake_run.h"
#include "pad_buttons.h"
#include "slip_ratio.h"
#include "wheel_slip.h"
#include "menu_help.h"
#include "hud_dial.h"
#include "hud_text.h"
#include "settings.h"
#include "hud_draw.h"
#include "hud_layout.h"
#include "plugin_state.h"
#include "hud_styles.h"
#include "config.h"
#include "dev_hud.h"
#include "engine_hook.h"
#include "hood_cam.h"
#include "hold_repeat.h"
#include "menu.h"
#include "telemetry_log.h"
#include "vehicle_probe.h"
#include "vicehook_exports.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>


// The pure game_state header spells out ViceHook's bits so it can be tested
// without the SDK; these keep the two in step.
static_assert(drivingoverhaul::kGameLoading == VH_STATE_LOADING, "state bit");
static_assert(drivingoverhaul::kGameFadedOut == VH_STATE_FADED_OUT,
              "state bit");
static_assert(drivingoverhaul::kGameFading == VH_STATE_FADING, "state bit");
static_assert(drivingoverhaul::kGameMap == VH_STATE_MAP, "state bit");
static_assert(drivingoverhaul::kGamePauseMenu == VH_STATE_PAUSE_MENU,
              "state bit");
static_assert(drivingoverhaul::kGamePaused == VH_STATE_PAUSED, "state bit");
static_assert(drivingoverhaul::kGameSwitching == VH_STATE_SWITCHING,
              "state bit");
static_assert(drivingoverhaul::kGameCutscene == VH_STATE_CUTSCENE, "state bit");
static_assert(drivingoverhaul::kGameDead == VH_STATE_DEAD, "state bit");
static_assert(drivingoverhaul::kGameShopMenu == VH_STATE_SHOP_MENU,
              "state bit");
static_assert(drivingoverhaul::kGamePhone == VH_STATE_PHONE, "state bit");

// Resolved by name later on: a loader without showNotification must not stop
// the plugin from importing at all (Windows error 127).
void notify(const char* text);

// The overlay primitives live in src/hud_draw.cpp; these declarations keep the
// call sites in this file reading as they always have.
using drivingoverhaul::activateMenuItem;
using drivingoverhaul::adjustDevOffset;
using drivingoverhaul::adjustDevRotation;
using drivingoverhaul::adjustDevSize;
using drivingoverhaul::adjustHoodOffset;
using drivingoverhaul::adjustManualGear;
using drivingoverhaul::adjustMenuItem;
using drivingoverhaul::applyDevPlacementDefaults;
using drivingoverhaul::assistColour;
using drivingoverhaul::assistShortName;
using drivingoverhaul::cachedTexture;
using drivingoverhaul::changeMenuTab;
using drivingoverhaul::currentMenuItem;
using drivingoverhaul::cycleDevEditTarget;
using drivingoverhaul::devSlotFromName;
using drivingoverhaul::devSlotName;
using drivingoverhaul::drawArcFill;
using drivingoverhaul::drawAssistChip;
using drivingoverhaul::drawDevHud;
using drivingoverhaul::drawGaugeNeedle;
using drivingoverhaul::drawHud;
using drivingoverhaul::DrawLineFn;
using drivingoverhaul::drawLineProc;
using drivingoverhaul::drawMenu;
using drivingoverhaul::drawNeedleHub;
using drivingoverhaul::drawNeedlePoly;
using drivingoverhaul::DrawPolyFn;
using drivingoverhaul::drawPolyProc;
using drivingoverhaul::drawStyledText;
using drivingoverhaul::DrawTextFontFn;
using drivingoverhaul::drawTextFontProc;
using drivingoverhaul::drawTinyChip;
using drivingoverhaul::handleMenuPad;
using drivingoverhaul::handleMenuPadToggle;
using drivingoverhaul::hudAnchor;
using drivingoverhaul::HudAnchor;
using drivingoverhaul::installHook;
using drivingoverhaul::keepHoodCam;
using drivingoverhaul::loadConfig;
using drivingoverhaul::logStyleState;
using drivingoverhaul::moveMenuSelection;
using drivingoverhaul::pageItemAt;
using drivingoverhaul::readVehicleField;
using drivingoverhaul::removeHook;
using drivingoverhaul::resolvePadBindingAtomics;
using drivingoverhaul::saveConfig;
using drivingoverhaul::setVehicleControlInput;
using drivingoverhaul::setVehicleControlOverride;
using drivingoverhaul::speedVector;
using drivingoverhaul::startHoodCam;
using drivingoverhaul::stopHoodCam;
using drivingoverhaul::updateHoodCam;
using drivingoverhaul::vehicleBrake;
using drivingoverhaul::vehicleControl;
using drivingoverhaul::vehicleHandbrake;
using drivingoverhaul::vehicleSteering;
using drivingoverhaul::vehicleThrottle;
using drivingoverhaul::viceHookExport;
using drivingoverhaul::wheelTraction;

// Learned per-gear grip ratios for the rpm/speed wheelspin detector.
drivingoverhaul::SlipRatioState g_slipState{};


// Logs every candidate fuel/coolant/indicator field name once a second, so one
// drive shows which of them this build actually answers.
std::atomic<bool> g_updateStarted{false};
std::atomic<bool> g_updateNotified{false};

std::ofstream g_telemetryFile;
std::string g_telemetryPath;
std::uint64_t g_lastTelemetryWrite = 0;

// Tuned in game and baked in, so a release ships the layout that was actually
// dialled in rather than the first guess. `Reset defaults` restores these too.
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
// Dev mode: nudge the selected readout on the active picture style. The offsets
// are window fractions and belong to that style alone, so tuning the cluster
// cannot move the Twin's lamps or the AMG gear field.
// ,/. rotates the selected arc (the fuel bar) in degrees.
// -/+ steps the selected readout's text size (a multiplier, not pixels).
// T steps through the readouts the active style actually has; a style with a
// single editable item simply stays on it.
// Set by F6, handled on the script thread because the switch is a game call.
std::atomic<bool> g_viewModeRequest{false};

// Which placement key is being held, and how long for. A tap moves the placement
// once; holding one past a second keeps it moving, so a big move is a slide
// instead of forty presses.
std::atomic<int> g_nudgeAxis{-1};
std::atomic<float> g_nudgeDelta{0.0f};
std::atomic<int> g_nudgeKey{0};
std::atomic<unsigned long long> g_nudgeHeldSince{0};
std::atomic<unsigned long long> g_nudgeLastMove{0};

// The six placement keys, as (key, axis, delta). One table so the key handler and
// the release tracking cannot disagree.
struct NudgeKey {
    int key;
    int axis;
    float delta;
};
constexpr NudgeKey kNudgeKeys[] = {
    {'U', 0, 0.01f},  {'J', 0, -0.01f}, {'H', 1, -0.01f},
    {'K', 1, 0.01f},  {'I', 2, 0.01f},  {'N', 2, -0.01f},
};
constexpr int kNudgeKeyCount =
    static_cast<int>(sizeof(kNudgeKeys) / sizeof(kNudgeKeys[0]));

void beginNudge(const NudgeKey& entry, unsigned long long now) {
    g_nudgeAxis.store(entry.axis, std::memory_order_relaxed);
    g_nudgeDelta.store(entry.delta, std::memory_order_relaxed);
    g_nudgeKey.store(entry.key, std::memory_order_relaxed);
    g_nudgeHeldSince.store(now, std::memory_order_relaxed);
    g_nudgeLastMove.store(now, std::memory_order_relaxed);
}

void endNudge(int key) {
    if (g_nudgeKey.load(std::memory_order_relaxed) == key) {
        g_nudgeAxis.store(-1, std::memory_order_relaxed);
        g_nudgeKey.store(0, std::memory_order_relaxed);
    }
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore,
           BOOL isUpNow) {
    if (isUpNow) {
        endNudge(static_cast<int>(key));
        return;
    }
    if (wasDownBefore)
        return;

    const int binding = g_bindingItem.load(std::memory_order_relaxed);
    if (binding >= 0) {
        if (key == VK_ESCAPE || key == VK_BACK) {
            g_bindingItem.store(-1, std::memory_order_relaxed);
            return;
        }
        const int bound = static_cast<int>(key);
        const bool usedByAnother =
            (binding != 47 &&
             bound == g_hoodCamKey.load(std::memory_order_relaxed)) ||
            (binding != 11 && bound == g_hudKey.load(std::memory_order_relaxed)) ||
            (binding != 48 && bound == g_seatCamKey.load(std::memory_order_relaxed)) ||
            (binding != 49 &&
             bound == g_interiorCamKey.load(std::memory_order_relaxed)) ||
            (binding != 50 &&
             bound == g_viewModeKey.load(std::memory_order_relaxed)) ||
            (binding != 51 &&
             bound == g_followCamKey.load(std::memory_order_relaxed));
        if (reservedActionKey(bound) || usedByAnother) {
            notify("Driving Overhaul: that key is reserved");
            g_bindingItem.store(-1, std::memory_order_relaxed);
            return;
        }
        if (binding == 5)
            g_upshiftKey.store(static_cast<int>(key),
                               std::memory_order_relaxed);
        else if (binding == 6)
            g_downshiftKey.store(static_cast<int>(key),
                                 std::memory_order_relaxed);
        else if (binding == 47)
            g_hoodCamKey.store(static_cast<int>(key),
                               std::memory_order_relaxed);
        else if (binding == 11)
            g_hudKey.store(static_cast<int>(key), std::memory_order_relaxed);
        else if (binding == 48)
            g_seatCamKey.store(static_cast<int>(key),
                               std::memory_order_relaxed);
        else if (binding == 49)
            g_interiorCamKey.store(static_cast<int>(key),
                                   std::memory_order_relaxed);
        else if (binding == 50)
            g_viewModeKey.store(static_cast<int>(key),
                                std::memory_order_relaxed);
        else if (binding == 51)
            g_followCamKey.store(static_cast<int>(key),
                                 std::memory_order_relaxed);
        g_bindingItem.store(-1, std::memory_order_relaxed);
        g_configDirty.store(true, std::memory_order_relaxed);
        return;
    }

    if (!g_menuOpen.load(std::memory_order_relaxed)) {
        if (key ==
            static_cast<DWORD>(g_hoodCamKey.load(std::memory_order_relaxed))) {
            g_hoodCamRequest.store(true, std::memory_order_relaxed);
            return;
        }
        if (key ==
            static_cast<DWORD>(g_seatCamKey.load(std::memory_order_relaxed))) {
            g_seatCamRequest.store(true, std::memory_order_relaxed);
            return;
        }

        // F5 is the interior view: the GoPro the driver tunes by hand.
        if (key ==
            static_cast<DWORD>(g_interiorCamKey.load(std::memory_order_relaxed))) {
            g_interiorCamRequest.store(true, std::memory_order_relaxed);
            return;
        }
        if (key ==
            static_cast<DWORD>(g_followCamKey.load(std::memory_order_relaxed))) {
            g_followCamRequest.store(true, std::memory_order_relaxed);
            return;
        }
        // F6 flips the game's own first-person mode, whatever this plugin's
        // cameras are doing: the way out of a first-person car that something
        // else left on.
        if (key ==
            static_cast<DWORD>(g_viewModeKey.load(std::memory_order_relaxed))) {
            g_viewModeRequest.store(true, std::memory_order_relaxed);
            return;
        }
        if (g_devMode.load(std::memory_order_relaxed)) {
            // One table for the six placement keys, so the press, the hold and
            // the release all read the same axes.
            for (int i = 0; i < kNudgeKeyCount; ++i) {
                if (key == static_cast<DWORD>(kNudgeKeys[i].key)) {
                    adjustHoodOffset(kNudgeKeys[i].axis, kNudgeKeys[i].delta);
                    beginNudge(kNudgeKeys[i], GetTickCount64());
                    return;
                }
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
        if (key ==
            static_cast<DWORD>(g_hudKey.load(std::memory_order_relaxed))) {
            toggleHud();
            return;
        }
        if (key ==
            static_cast<DWORD>(g_upshiftKey.load(std::memory_order_relaxed))) {
            adjustManualGear(1);
            return;
        }
        if (key == static_cast<DWORD>(
                       g_downshiftKey.load(std::memory_order_relaxed))) {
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
            cycleMode(1);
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
        cycleMode(1);
        break;
    default:
        break;
    }
}

// ViceHook 0.28.1 exports gameFieldGet: engine speed and the gearbox numbers
// by name, found in the running build. Resolved dynamically so the plugin still
// loads on older loaders, where the gearbox hook stays the only source.
// One line per verdict change: the raw value, so the log names the scale this
// build reports (0..1 or 0..1000) and whether the lamp was on for it.
void logEngineHealth(float health, bool damaged) {
    static bool logged = false;
    static bool lastDamaged = false;
    if (logged && damaged == lastDamaged)
        return;
    logged = true;
    lastDamaged = damaged;

    char message[160] = {};
    std::snprintf(
        message, sizeof(message),
        "Driving Overhaul: engine health %.3f (share %.2f) -> lamp %s", health,
        drivingoverhaul::engineHealthShare(health), damaged ? "on" : "off");
    logLine(message);
}

// Launch grip. The car's own low-speed traction loss, scaled down while launch
// control holds the car so the driven wheels bite instead of smoking the tyres:
// the loader's chassis field (ViceHook 0.29.2+), not a scripted cut. The field
// belongs to the car instance, so every path that loses the car writes the
// stock value back. A hot reload during a launch is the one case that cannot
// (the export is script-thread only and the unload handler is not), which
// leaves that one car tuned until it despawns.
void applyLaunchGrip(Entity vehicle, bool active) {
    // A different car, or none: the write we made is on the old one.
    if (!(g_launchGripVehicle == vehicle)) {
        if (g_launchGripApplied && g_launchGripVehicle.valid())
            drivingoverhaul::writeVehicleHandlingField(
                g_launchGripVehicle,
                drivingoverhaul::kHandlingLowSpeedTractionLoss,
                g_launchGripStock);
        g_launchGripApplied = false;
        g_launchGripVehicle = Entity{};
        g_launchGripStock = 0.0f;
    }

    if (!active) {
        if (g_launchGripApplied && g_launchGripVehicle == vehicle)
            drivingoverhaul::writeVehicleHandlingField(
                vehicle, drivingoverhaul::kHandlingLowSpeedTractionLoss,
                g_launchGripStock);
        g_launchGripApplied = false;
        g_launchGripVehicle = Entity{};
        g_launchGripStock = 0.0f;
        return;
    }

    if (!vehicle.valid())
        return;

    if (g_launchGripStock <= 0.0f &&
        !drivingoverhaul::readVehicleHandlingField(
            vehicle, drivingoverhaul::kHandlingLowSpeedTractionLoss,
            g_launchGripStock)) {
        // A loader older than 0.29.2, or a car with no chassis record: say so
        // once, so a launch that still spins is not blamed on the tuning.
        static bool loggedUnavailable = false;
        if (!loggedUnavailable) {
            loggedUnavailable = true;
            logLine("Driving Overhaul: launch grip unavailable "
                    "(ViceHook 0.29.2+)");
        }
        return;
    }

    const float target = drivingoverhaul::launchGripValue(
        g_launchGripStock, g_launchGrip.load(std::memory_order_relaxed), true);
    if (!std::isfinite(target)) {
        // Turned back to stock mid-launch: put the car's own value back.
        if (g_launchGripApplied && g_launchGripVehicle == vehicle)
            drivingoverhaul::writeVehicleHandlingField(
                vehicle, drivingoverhaul::kHandlingLowSpeedTractionLoss,
                g_launchGripStock);
        g_launchGripApplied = false;
        g_launchGripVehicle = Entity{};
        g_launchGripStock = 0.0f;
        return;
    }

    if (!drivingoverhaul::writeVehicleHandlingField(
            vehicle, drivingoverhaul::kHandlingLowSpeedTractionLoss, target))
        return;

    g_launchGripVehicle = vehicle;
    if (!g_launchGripApplied) {
        g_launchGripApplied = true;
        char message[160] = {};
        std::snprintf(message, sizeof(message),
                      "Driving Overhaul: launch grip %.2f -> %.2f "
                      "(low-speed traction loss)",
                      g_launchGripStock, target);
        logLine(message);
    }
}

// The car's own brake record: force scaled by the strength setting and, when
// the player moves it off stock, the front/rear split. Per instance, so every
// path that loses the car puts the model's values back, exactly like the launch
// grip. Returns true when the fields were written, which is what tells the
// caller the velocity bleed is not needed.
bool applyBrakeHandling(Entity vehicle, bool braking, float strength,
                        float bias) {
    static Entity fieldVehicle;
    static float stockForce = 0.0f;
    static float stockBias = -1.0f;
    static bool applied = false;

    // Writes the model's values back to whichever car was tuned.
    auto restore = [](Entity target) {
        if (stockForce > 0.0f)
            drivingoverhaul::writeVehicleHandlingField(
                target, drivingoverhaul::kHandlingBrakeForce, stockForce);
        if (stockBias >= 0.0f)
            drivingoverhaul::writeVehicleHandlingField(
                target, drivingoverhaul::kHandlingBrakeBias, stockBias);
        applied = false;
    };

    if (!(fieldVehicle == vehicle)) {
        if (applied && fieldVehicle.valid())
            restore(fieldVehicle);
        fieldVehicle = Entity{};
        stockForce = 0.0f;
        stockBias = -1.0f;
    }

    if (!braking || !vehicle.valid()) {
        if (applied && fieldVehicle == vehicle)
            restore(vehicle);
        fieldVehicle = Entity{};
        stockForce = 0.0f;
        stockBias = -1.0f;
        return false;
    }

    // The stock values are read once per car: writing first and reading after
    // would save the tuned value as the stock one.
    if (stockForce <= 0.0f)
        drivingoverhaul::readVehicleHandlingField(
            vehicle, drivingoverhaul::kHandlingBrakeForce, stockForce);
    if (stockBias < 0.0f)
        drivingoverhaul::readVehicleHandlingField(
            vehicle, drivingoverhaul::kHandlingBrakeBias, stockBias);

    const drivingoverhaul::BrakeHandling target =
        drivingoverhaul::brakeHandling(stockForce, stockBias, strength, bias);
    if (!target.active())
        return false;

    bool wrote = false;
    if (target.writeForce)
        wrote = drivingoverhaul::writeVehicleHandlingField(
                    vehicle, drivingoverhaul::kHandlingBrakeForce,
                    target.brakeForce) ||
                wrote;
    if (target.writeBias)
        wrote =
            drivingoverhaul::writeVehicleHandlingField(
                vehicle, drivingoverhaul::kHandlingBrakeBias, target.bias) ||
            wrote;
    if (wrote) {
        fieldVehicle = vehicle;
        if (!applied) {
            // One line per car: what the loader was asked for, so a strength
            // that does nothing can be told apart from one the loader refused.
            char line[160] = {};
            std::snprintf(
                line, sizeof(line),
                "Driving Overhaul: brake force %.2f -> %.2f, bias "
                "%.2f -> %.2f",
                stockForce, target.writeForce ? target.brakeForce : stockForce,
                stockBias, target.writeBias ? target.bias : stockBias);
            logLine(line);
        }
        applied = true;
    }
    return wrote;
}

void scriptMain() {
    uint64_t noGameBaseSince = 0;
    bool loggedBridge = false;
    // The plugin's own cost per frame, measured with the high-resolution counter
    // because a tenth of a millisecond matters here and GetTickCount64 is coarser
    // than that. Published every two seconds for the dev overlay.
    LARGE_INTEGER clockFrequency = {};
    QueryPerformanceFrequency(&clockFrequency);
    LARGE_INTEGER tickStart = {};
    unsigned long long lastCameraSwitches = drivingoverhaul::hoodCamSwitches();
    float windowSumMs = 0.0f;
    float windowWorstMs = 0.0f;
    float windowHudMs = 0.0f;
    int windowFrames = 0;
    uint64_t windowSince = 0;

    for (;;) {
        QueryPerformanceCounter(&tickStart);
        static uint64_t lastFrameMs = 0;
        const uint64_t frameNow = GetTickCount64();
        const float dtSec =
            lastFrameMs == 0
                ? 0.0f
                : std::fmin(static_cast<float>(frameNow - lastFrameMs) /
                                1000.0f,
                            0.1f);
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
                    logLine("Driving Overhaul: game base unavailable after 5s; "
                            "hook not installed");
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

        // ViceHook's game state: the overlay and the assists step aside while
        // the player is not driving — map, phone, cutscene, pause, shop, dead.
        // Those bits come from reading the game's code rather than from a test
        // run, so the transition is logged once each way: that line is how we
        // learn whether a bit fires on this build at all.
        const std::uint32_t gameState = drivingoverhaul::gameStateNow();
        const bool hideHud = drivingoverhaul::hudHidden(gameState);
        const bool assistsSuppressed =
            drivingoverhaul::assistsSuppressed(gameState);
        {
            static bool lastHidden = false;
            if (hideHud != lastHidden) {
                lastHidden = hideHud;
                const char* why = drivingoverhaul::gameStateName(gameState);
                char line[128] = {};
                std::snprintf(line, sizeof(line),
                              "Driving Overhaul: hud %s (state 0x%X%s%s)",
                              hideHud ? "hidden" : "shown", gameState,
                              why[0] != '\0' ? " " : "", why);
                logLine(line);
            }
        }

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
            g_engineDamaged.store(false, std::memory_order_relaxed);
        }

        float speed = 0.0f;
        float slip = 0.0f;
        Entity vehicle{};
        bool onGround = false;
        bool onWheels = false;
        if (seated) {
            vehicle = PED::GET_VEHICLE_PED_IS_USING(player, FALSE);
            speed = ENTITY::GET_ENTITY_SPEED(vehicle);
            g_telemetryModel.store(ENTITY::GET_ENTITY_MODEL(vehicle),
                                   std::memory_order_relaxed);
            // Check-engine light. The reading is logged whenever its verdict
            // changes, so a drive says which scale this build reports instead of
            // leaving the threshold to guesswork.
            const float engineHealth =
                VEHICLE::GET_VEHICLE_ENGINE_HEALTH(vehicle);
            const bool engineDamaged =
                drivingoverhaul::engineWarnOn(engineHealth);
            g_engineDamaged.store(engineDamaged, std::memory_order_relaxed);
            logEngineHealth(engineHealth, engineDamaged);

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
            onWheels = VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(vehicle) != 0;
        }

        // A helicopter or plane answers that with false, and it is the only
        // vehicle-class signal this build exposes. The verdict is latched for the
        // vehicle rather than read per frame, because a car in the air also
        // answers false: an airborne car is still a car, a rotorcraft never
        // becomes one.
        static Entity verdictVehicle{};
        static bool verdictWheeled = false;
        if (!(verdictVehicle == vehicle)) {
            verdictVehicle = vehicle;
            verdictWheeled = false;
        }
        if (seated && onWheels)
            verdictWheeled = true;
        const bool assistsAllowed =
            drivingoverhaul::assistsApplyToVehicle(seated, verdictWheeled) &&
            !assistsSuppressed;
        const float padThrottle = static_cast<float>(pad.rightTrigger) / 255.0f;
        const float controlThrottle = seated ? vehicleThrottle(vehicle) : NAN;
        const float throttleInput =
            std::isfinite(controlThrottle)
                ? std::fmax(controlThrottle, padThrottle)
                : padThrottle;
        g_rightTrigger.store(throttleInput, std::memory_order_relaxed);
        if (seated)
            g_telemetryThrottle.store(throttleInput, std::memory_order_relaxed);
        g_telemetrySpeed.store(speed, std::memory_order_relaxed);

        const bool hoodRequested =
            g_hoodCamRequest.exchange(false, std::memory_order_relaxed);
        const bool seatRequested =
            g_seatCamRequest.exchange(false, std::memory_order_relaxed);
        const bool interiorRequested =
            g_interiorCamRequest.exchange(false, std::memory_order_relaxed);
        const bool followRequested =
            g_followCamRequest.exchange(false, std::memory_order_relaxed);

        keepHoodCam(vehicle, seated);





        if (hoodRequested || seatRequested || interiorRequested ||
            followRequested) {
            const drivingoverhaul::CameraKind wanted =
                interiorRequested ? drivingoverhaul::kCameraInterior
                : followRequested ? drivingoverhaul::kCameraFollow
                : seatRequested   ? drivingoverhaul::kCameraSeat
                                  : drivingoverhaul::kCameraHood;
            const char* which = drivingoverhaul::cameraKindName(wanted);
            char onText[64] = {};
            char offText[64] = {};
            std::snprintf(onText, sizeof(onText),
                          "Driving Overhaul: %s camera on", which);
            std::snprintf(offText, sizeof(offText),
                          "Driving Overhaul: %s camera off", which);
            if (!seated || !vehicle.valid()) {
                // On foot the camera keys do nothing, and say nothing: the press
                // arrives whenever the player is nowhere near a car, and a toast
                // for a key that is simply not applicable is noise.
            } else if (g_hoodCamActive &&
                       drivingoverhaul::hoodCamKind() == wanted) {
                stopHoodCam();
                notify(offText);
            } else {
                // Another view's key switches straight to it rather than leaving
                // two script cameras fighting over the frame.
                if (g_hoodCamActive)
                    stopHoodCam();
                if (startHoodCam(vehicle, wanted))
                    notify(onText);
                else
                    notify("Driving Overhaul: camera unavailable");
            }
        }

        // RS looks back while the hood camera renders. The guard keeps the button
        // with the game whenever the camera is not ours or the menu owns the pad.
        const bool hoodLookBack =
            drivingoverhaul::padLookBackAllowed(
                seated, g_menuOpen.load(std::memory_order_relaxed),
                g_hoodCamActive) &&
            drivingoverhaul::padButtonDown(
                pad.buttons, drivingoverhaul::kPadButtonHoodLookBack);

        // The right stick pans the view in both directions, front and rear: left
        // leans it left, right leans it right, with a deadzone so a resting stick
        // stays centred. It is relative to whichever view is mounted, so the rear
        // view still looks straight back at rest.
        const float hoodYaw = drivingoverhaul::hoodCamStickYaw(pad.thumbRX);

        updateHoodCam(vehicle, hoodLookBack, hoodYaw);

        // A held placement key keeps moving after a second, so a big move is one
        // hold rather than a stream of taps.
        {
            const int axis = g_nudgeAxis.load(std::memory_order_relaxed);
            if (axis >= 0) {
                const unsigned long long now = GetTickCount64();
                const unsigned long long held =
                    now - g_nudgeHeldSince.load(std::memory_order_relaxed);
                const unsigned long long since =
                    now - g_nudgeLastMove.load(std::memory_order_relaxed);
                if (drivingoverhaul::holdRepeatDue(held, since)) {
                    g_nudgeLastMove.store(now, std::memory_order_relaxed);
                    adjustHoodOffset(
                        axis, g_nudgeDelta.load(std::memory_order_relaxed));
                }
            }
        }

        if (g_viewModeRequest.exchange(false, std::memory_order_relaxed)) {
            const bool turnOn = !drivingoverhaul::gameFirstPersonMode();
            drivingoverhaul::setGameFirstPersonMode(turnOn);
            notify(turnOn ? "Driving Overhaul: view: game first person"
                          : "Driving Overhaul: view: game third person");
        }

        const drivingoverhaul::AssistMode tcMode =
            drivingoverhaul::assistModeFromInt(
                g_tcMode.load(std::memory_order_relaxed));
        const drivingoverhaul::AssistMode scMode =
            drivingoverhaul::assistModeFromInt(
                g_scMode.load(std::memory_order_relaxed));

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
        const drivingoverhaul::LaunchOutput launch =
            drivingoverhaul::computeLaunch(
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

        // Every launch is timed from the moment the brake comes up. Without a
        // number, a grip setting can only be judged by feel, and two launches
        // off the same road are the only honest comparison: the summary lands
        // on screen a few seconds later, and in the CSV when logging is on.
        static drivingoverhaul::LaunchRunState launchRun;
        static float launchRunGrip = 1.0f;
        {
            const drivingoverhaul::LaunchRunStep runStep =
                drivingoverhaul::updateLaunchRun(
                    launchRun,
                    launch.state == drivingoverhaul::LaunchState::Launched,
                    launchInput.throttle >= launchConfig.pedalThreshold, speed,
                    GetTickCount64());
            launchRun = runStep.state;
            if (runStep.started)
                launchRunGrip = g_launchGrip.load(std::memory_order_relaxed);
            if (runStep.finished) {
                const float t100 = runStep.state.timeTo100Kph;
                const float t200 =
                    drivingoverhaul::launchTime100To200(runStep.state);
                char mark[96] = {};
                if (t100 >= 0.0f && t200 >= 0.0f)
                    std::snprintf(mark, sizeof(mark),
                                  "0-100 km/h %.2f s, 100-200 %.2f s", t100,
                                  t200);
                else if (t100 >= 0.0f)
                    std::snprintf(mark, sizeof(mark), "0-100 km/h %.2f s",
                                  runStep.state.timeTo100Kph);
                else if (runStep.state.timeTo60Kph >= 0.0f)
                    std::snprintf(mark, sizeof(mark), "0-60 km/h %.2f s",
                                  runStep.state.timeTo60Kph);
                else
                    std::snprintf(mark, sizeof(mark), "no mark");
                char text[224] = {};
                char gripText[16] = {};
                // The line carries the values the Log tab stores: a time
                // without them cannot be compared with the next one, and the
                // drive/TC modes change the launch as much as the grip does.
                std::snprintf(
                    text, sizeof(text),
                    "Launch grip %s @ %.2f RPM: %s, %.0f m (%s, TC %s)",
                    drivingoverhaul::runGripLabel(launchRunGrip, gripText,
                                                  sizeof(gripText)),
                    launchConfig.targetRpm, mark, runStep.state.distanceM,
                    driveModeName(g_mode.load(std::memory_order_relaxed)),
                    drivingoverhaul::assistModeName(tcMode));
                if (g_timingLog.load(std::memory_order_relaxed)) {
                    logLine(text);
                    notify(text);
                }

                // The session's bests, with the settings that set them, for the
                // menu's Log tab. A new best is worth saying out loud; a worse
                // run is not.
                drivingoverhaul::RunRecord record;
                record.timeTo100Kph = runStep.state.timeTo100Kph;
                record.time100To200 = t200;
                record.distanceM = runStep.state.distanceM;
                record.grip = launchRunGrip;
                record.launchRpm = launchConfig.targetRpm;
                record.driveMode = g_mode.load(std::memory_order_relaxed);
                record.tcMode = static_cast<int>(tcMode);
                record.scMode = static_cast<int>(scMode);
                const drivingoverhaul::RunLogUpdate logUpdate =
                    drivingoverhaul::addRun(g_runLog, record);
                if (logUpdate.newBest100 || logUpdate.newBest100to200) {
                    char marks[128] = {};
                    int used = 0;
                    if (logUpdate.newBest100)
                        used += std::snprintf(
                            marks + used,
                            sizeof(marks) - static_cast<std::size_t>(used),
                            "0-100 %.2f s", runStep.state.timeTo100Kph);
                    if (logUpdate.newBest100to200)
                        used += std::snprintf(
                            marks + used,
                            sizeof(marks) - static_cast<std::size_t>(used),
                            "%s100-200 %.2f s", used > 0 ? ", " : "", t200);
                    char best[192] = {};
                    std::snprintf(best, sizeof(best),
                                  "Driving Overhaul: best %s (launch %.2f RPM)",
                                  marks, record.launchRpm);
                    if (g_timingLog.load(std::memory_order_relaxed)) {
                        logLine(best);
                        notify(best);
                    }
                }
            }
        }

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
                seated, g_menuOpen.load(std::memory_order_relaxed),
                launchActive);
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
                                cycleMode(1);
                            else if (i == 1)
                                cycleTcMode(1);
                            else
                                cycleScMode(1);
                        }
                    }
                }
                held[i] = down;
            }
        }

        static int lastTcMode = -1;
        if (tcMode != drivingoverhaul::assistModeFromInt(lastTcMode)) {
            if (g_lastAssistVehicle.valid())
                VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(g_lastAssistVehicle,
                                                          1.0f);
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

        if (assistsAllowed && vehicle.valid()) {
            // Engine speed and gear straight from the game's fields: no
            // gearbox-hook identification needed, so the HUD, assists and
            // launch control work from the first frame in any car.
            float fieldValue = 0.0f;
            float redline = 0.0f;
            if (readVehicleField(vehicle, "vehicle.engine.speed", fieldValue) &&
                std::isfinite(fieldValue) &&
                readVehicleField(vehicle, "vehicle.engine.redline_speed",
                                 redline) &&
                std::isfinite(redline) && redline > 1.0f) {
                g_telemetryRpm.store(fieldValue / redline,
                                     std::memory_order_relaxed);
                g_telemetryRpmAbs.store(drivingoverhaul::engineRpm(fieldValue),
                                        std::memory_order_relaxed);
            }
            if (readVehicleField(vehicle, "vehicle.gearbox.current_gear",
                                 fieldValue))
                g_telemetryGear.store(static_cast<int>(fieldValue),
                                      std::memory_order_relaxed);
            if (readVehicleField(vehicle, "vehicle.gearbox.first_forward_gear",
                                 fieldValue))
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
                "vehicle.engine.temperature",
                "vehicle.engine.coolant_temperature",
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
                g_fuelLevel.store(
                    fuelField != nullptr &&
                            readVehicleField(vehicle, fuelField, clusterValue)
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
            g_coolantC.store(
                coolantField != nullptr &&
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
            g_indicatorLeft.store(indicatorLeftField != nullptr &&
                                      readVehicleField(vehicle,
                                                       indicatorLeftField,
                                                       clusterValue) &&
                                      clusterValue > 0.5f,
                                  std::memory_order_relaxed);
            g_indicatorRight.store(indicatorRightField != nullptr &&
                                       readVehicleField(vehicle,
                                                        indicatorRightField,
                                                        clusterValue) &&
                                       clusterValue > 0.5f,
                                   std::memory_order_relaxed);

            // Say once per session which of them this build answered. Without
            // this line a missing needle is indistinguishable from a wrong field
            // name, and the answer costs one log entry instead of a guessing game.
            static bool loggedClusterSources = false;
            if (!loggedClusterSources) {
                loggedClusterSources = true;
                char line[320] = {};
                std::snprintf(
                    line, sizeof(line),
                    "cluster sources: fuel_field=%s fuel_native=%s "
                    "coolant=%s left=%s right=%s",
                    fuelField != nullptr ? fuelField : "none",
                    fuelFromNative ? "ok" : "no",
                    coolantField != nullptr ? coolantField : "none",
                    indicatorLeftField != nullptr ? indicatorLeftField : "none",
                    indicatorRightField != nullptr ? indicatorRightField
                                                   : "none");
                logLine(line);
            }

            if (g_clusterProbe.load(std::memory_order_relaxed)) {
                static std::uint64_t lastProbe = 0;
                const std::uint64_t nowMs = GetTickCount64();
                if (nowMs - lastProbe >= 1000) {
                    lastProbe = nowMs;
                    static const char* const kProbeNames[] = {
                        "vehicle.engine.fuel",
                        "vehicle.engine.fuel_level",
                        "vehicle.fuel",
                        "vehicle.fuel.level",
                        "vehicle.engine.temperature",
                        "vehicle.engine.coolant_temperature",
                        "vehicle.coolant.temperature",
                        "vehicle.lights.indicator_left",
                        "vehicle.lights.indicator_right",
                        "vehicle.lights.indicator",
                        "vehicle.lights.hazard",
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
                logLine(
                    readVehicleField(vehicle, "vehicle.engine.speed",
                                     fieldValue)
                        ? "Driving Overhaul: engine fields available (0.28+)"
                        : "Driving Overhaul: engine fields unavailable; "
                          "gearbox hook in use");
            }

            // A torque cut cannot hold engine speed at a standstill:
            // revs the engine for the burnout regardless of power. Launch
            // control therefore writes the driver's inputs itself (VISE's
            // 1.0.2.1 research): brake held, throttle bang-banged around the
            // target RPM. Releasing the override hands the pad back.
            if (launch.state == drivingoverhaul::LaunchState::Armed ||
                launch.state == drivingoverhaul::LaunchState::Holding) {
                const bool over =
                    launchInput.rpmShare >= launchConfig.targetRpm;
                setVehicleControlOverride(vehicle, true);
                setVehicleControlInput(vehicle, 0x0E83633Cu, 1.0f);  // brake
                setVehicleControlInput(vehicle, 0x281E61A5u,
                                       1.0f);  // handbrake
                setVehicleControlInput(vehicle, 0xEA0151DCu,
                                       over ? 0.0f : 1.0f);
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

            // The grip write rides the same window as the input override:
            // armed, holding, and the launch itself.
            applyLaunchGrip(vehicle, launchActive);

            drivingoverhaul::AssistInput assistInput{};
            assistInput.throttle = throttleInput;
            assistInput.speedMps = speed;
            assistInput.slipDegrees = slip;
            assistInput.wheelTraction = launchInput.wheelTraction;
            assistInput.onGround = onGround;
            assistInput.handbrake = vehicleHandbrake(vehicle) > 0.1f;
            g_handbrakeOn.store(assistInput.handbrake,
                                std::memory_order_relaxed);

            // The wheels answer directly when the loader exposes them: a
            // driven wheel's road speed against the car's. The rpm/speed
            // differential below stays as the fallback, and for the frames
            // where no wheel is readable.
            drivingoverhaul::WheelSample
                wheels[drivingoverhaul::kWheelSlipMaxWheels] = {};
            const int wheelCount = readVehicleWheels(
                vehicle, wheels, drivingoverhaul::kWheelSlipMaxWheels);
            drivingoverhaul::WheelSlipInput wheelInput;
            wheelInput.wheelCount = wheelCount;
            for (int i = 0; i < wheelCount; ++i)
                wheelInput.wheels[i] = wheels[i];
            wheelInput.groundSpeedMps = speed;
            const drivingoverhaul::WheelSlipResult wheelSlip =
                drivingoverhaul::measureWheelSlip(
                    wheelInput,
                    g_tcSlipTrigger.load(std::memory_order_relaxed));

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
            const bool wheelspin =
                wheelSlip.measured ? wheelSlip.spinning : slipResult.spinning;
            assistInput.wheelspin = wheelspin;
            assistInput.slipSeverity =
                wheelSlip.measured ? wheelSlip.severity : slipResult.severity;

            // Say which signal is live, once per change: a silent fallback
            // looks exactly like a working upgrade.
            static int loggedWheelSource = -1;
            const int wheelSource =
                wheelSlip.measured ? wheelSlip.drivenWheels : 0;
            if (wheelSource != loggedWheelSource) {
                loggedWheelSource = wheelSource;
                char line[128] = {};
                if (wheelSource > 0)
                    std::snprintf(line, sizeof(line),
                                  "Driving Overhaul: wheel slip from %d driven "
                                  "wheels",
                                  wheelSource);
                else
                    std::snprintf(line, sizeof(line),
                                  "Driving Overhaul: wheel slip from rpm/speed "
                                  "(no wheel data)");
                logLine(line);
            }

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
                const float escPower =
                    1.0f -
                    drivingoverhaul::kStabilityMaxCut * assist.stabilityCut;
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
                VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(vehicle,
                                                          g_smoothedPowerScale);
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
            // Read once: the assist and the brake test both need the pedal.
            const float brakePedal = vehicleBrake(vehicle);
            drivingoverhaul::BrakeAssistOutput brakeOut{};
            if (!launchActive && brakeAssistEnabled) {
                brakeOut = drivingoverhaul::computeBrakeAssist(
                    brakePedal, vehicleThrottle(vehicle), speed, brakeStrength,
                    brakeBias, dtSec,
                    drivingoverhaul::handlingFieldsAvailable(),
                    g_brakeBoost.load(std::memory_order_relaxed));
            }

            // The extra stopping power goes into the car's own brake record, so
            // the native brake input stays the pedal. Only a loader without
            // those fields needs the velocity bleed.
            const bool brakeField = applyBrakeHandling(
                vehicle, brakeOut.active, brakeStrength, brakeBias);

            if (brakeOut.active) {
                vh::invoke<void>(0xA1F1DEE0AEDBD5CFull, vehicle,
                                 brakeField ? brakeOut.pedal
                                            : brakeOut.brakeAmount);
                g_brakeVehicle = vehicle;
                g_brakeApplied = true;

                // Above the grip limit the strength is delivered by bleeding
                // speed, so this runs whether or not the field was written.
                if (brakeOut.speedScale < 0.999f) {
                    Vector3 velocity = speedVector(vehicle);
                    // The velocity getter is unnamed in the SDK and returns a
                    // zero vector when it is missing; never write that back or
                    // the car would stop dead.
                    const float magnitude = std::sqrt(velocity.x * velocity.x +
                                                      velocity.y * velocity.y +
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

            // A stop from 100 km/h, timed like a launch: the number that says
            // whether a brake setting did anything. Lifting cancels the run.
            static drivingoverhaul::BrakeRunState brakeRun;
            static float brakeRunStrength = 1.0f;
            static float brakeRunBias = 0.0f;
            {
                const bool braking =
                    std::isfinite(brakePedal) && brakePedal >= 0.30f;
                const drivingoverhaul::BrakeRunStep brakeStep =
                    drivingoverhaul::updateBrakeRun(brakeRun, braking, speed,
                                                    GetTickCount64());
                brakeRun = brakeStep.state;
                if (brakeStep.started) {
                    brakeRunStrength = brakeStrength;
                    brakeRunBias = brakeBias;
                }
                if (brakeStep.finished && brakeStep.completed) {
                    const float seconds = drivingoverhaul::brakeRunSeconds(
                        brakeStep.state, GetTickCount64());
                    if (seconds >= drivingoverhaul::kBrakeRunMinSeconds) {
                        drivingoverhaul::BrakeRecord record;
                        record.distanceM = brakeStep.state.distanceM;
                        record.seconds = seconds;
                        record.strength = brakeRunStrength;
                        record.bias = brakeRunBias;
                        record.startKph = brakeStep.state.startKph;
                        // Stops from different speeds are compared by this
                        // number, not by the raw distance.
                        const float from100 =
                            drivingoverhaul::brakeDistanceFrom100(record);
                        const bool best =
                            drivingoverhaul::addBrakeRun(g_runLog, record);
                        char text[192] = {};
                        std::snprintf(
                            text, sizeof(text),
                            "Brake %.0f-0: %.1f m in %.2f s, %.1f m from 100 "
                            "(strength %.2f, bias %+.2f)%s",
                            brakeStep.state.startKph, brakeStep.state.distanceM,
                            seconds, from100, brakeRunStrength, brakeRunBias,
                            best ? " - best" : "");
                        if (g_timingLog.load(std::memory_order_relaxed)) {
                            logLine(text);
                            notify(text);
                        }
                    }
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
                vh::invoke<void>(0xA1F1DEE0AEDBD5CFull, g_lastAssistVehicle,
                                 0.0f);
            if (g_brakeHandbrakePulsed) {
                VEHICLE::SET_VEHICLE_HANDBRAKE(g_lastAssistVehicle, FALSE);
                g_brakeHandbrakePulsed = false;
            }
            g_brakeApplied = false;
            g_brakeVehicle = Entity{};
            VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(g_lastAssistVehicle,
                                                      1.0f);
            g_lastAssistVehicle = Entity{};
            // Leaving the car puts the stock traction loss back on it.
            applyLaunchGrip(Entity{}, false);
            // And its stock brake force: both live in the car's own record.
            applyBrakeHandling(Entity{}, false, 0.0f, 0.0f);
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
                const int downPad =
                    g_downshiftPad.load(std::memory_order_relaxed);
                char text[160];
                if (drivingoverhaul::padButtonMask(upPad) != 0 &&
                    drivingoverhaul::padButtonMask(downPad) != 0) {
                    std::snprintf(
                        text, sizeof(text),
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

        LARGE_INTEGER hudStart = {};
        QueryPerformanceCounter(&hudStart);
        if (!hideHud)
            drawHud();
        drawDevHud();
        {
            LARGE_INTEGER hudEnd = {};
            QueryPerformanceCounter(&hudEnd);
            if (clockFrequency.QuadPart > 0) {
                windowHudMs += static_cast<float>(
                                   (hudEnd.QuadPart - hudStart.QuadPart) * 1000) /
                               static_cast<float>(clockFrequency.QuadPart);
            }
        }

        {
            LARGE_INTEGER tickEnd = {};
            QueryPerformanceCounter(&tickEnd);
            // A frame that started or stopped a camera spent its time in the
            // game's 400 ms render check, not on this plugin's work.
            const unsigned long long switches = drivingoverhaul::hoodCamSwitches();
            const bool cameraFrame = switches != lastCameraSwitches;
            lastCameraSwitches = switches;
            if (clockFrequency.QuadPart > 0 && !cameraFrame) {
                const float ms = static_cast<float>(
                                     (tickEnd.QuadPart - tickStart.QuadPart) *
                                     1000) /
                                 static_cast<float>(clockFrequency.QuadPart);
                windowSumMs += ms;
                if (ms > windowWorstMs)
                    windowWorstMs = ms;
                ++windowFrames;
                const uint64_t now = GetTickCount64();
                if (windowSince == 0)
                    windowSince = now;
                if (now - windowSince >= 2000 && windowFrames > 0) {
                    g_frameMsAvg.store(
                        static_cast<float>(now - windowSince) /
                            static_cast<float>(windowFrames),
                        std::memory_order_relaxed);
                    g_pluginMsAvg.store(windowSumMs / static_cast<float>(windowFrames),
                                        std::memory_order_relaxed);
                    g_pluginMsWorst.store(windowWorstMs,
                                          std::memory_order_relaxed);
                    g_pluginMsHud.store(windowHudMs / static_cast<float>(windowFrames),
                                        std::memory_order_relaxed);
                    windowSumMs = 0.0f;
                    windowWorstMs = 0.0f;
                    windowHudMs = 0.0f;
                    windowFrames = 0;
                    windowSince = now;
                }
            }
        }

        WAIT(0);
    }
}


BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        GetModuleFileNameA(module, g_iniPath, MAX_PATH);
        char* slash = std::strrchr(g_iniPath, '\\');
        if (slash != nullptr)
            std::snprintf(slash + 1,
                          MAX_PATH - static_cast<int>(slash + 1 - g_iniPath),
                          "DrivingOverhaul.ini");
        const std::string iniPath(g_iniPath);
        const std::size_t separator = iniPath.find_last_of("\\/");
        if (separator != std::string::npos)
            setTelemetryPath((iniPath.substr(0, separator + 1) +
                              "DrivingOverhaul-telemetry.csv")
                                 .c_str());
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
        // Added in a later ViceHook than some players run; without it the
        // plugin still works and the script loop saves the INI.
        using UnloadFn = void (*)(HMODULE, void (*)());
        const UnloadFn unload =
            viceHookExport<UnloadFn>("unloadHandlerRegister");
        if (unload != nullptr) {
            unload(module, onUnload);
        } else {
            logLine(
                "Driving Overhaul: this ViceHook has no "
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
