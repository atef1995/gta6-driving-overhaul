#include "dev_hud.h"

#include "fps_cost.h"
#include "hood_cam.h"
#include "hud_draw.h"
#include "camera_profiles.h"
#include "natives.h"  // drawRect/drawText
#include "hud_layout.h"
#include "hood_cam.h"
#include "plugin_state.h"

#include <cstdint>
#include <cstdio>

// Placement editing exists because a picture style's readouts are tuned by eye,
// not by a test: dev mode overlays the values and moves the selected one, and the
// tuned numbers persist through the settings table's dev_ keys.
namespace drivingoverhaul {

// The editor's own lookups, defined below the overlay that uses them.
Placement* devEditSlot(int style, int target);
const char* devEditName(int style, int target);
int needleCountForStyle(int style);
bool styleDrawsAssistLamps(int style);

void drawDevHud() {
    // Dev mode owns this panel, not Show HUD: it is the instrument you use while
    // tuning, including the cost readout, so turning the driving overlay off must
    // leave it on screen.
    if (!g_devMode.load(std::memory_order_relaxed) ||
        !g_inVehicle.load(std::memory_order_relaxed) ||
        g_menuOpen.load(std::memory_order_relaxed))
        return;

    drawRect(0.02f, 0.02f, 0.56f, 0.168f, 0x07080AFF);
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
    drawText("U/J fwd/back  H/K left/right  I/N up/down", 0.032f, 0.070f,
             0.011f, 0x93A1B2FF, 0);
    // The plugin's own cost, averaged over the last two seconds, with the worst
    // single frame in that window beside it: the same two numbers the console's
    // perf prints, without typing anything while driving.
    const float frameMs = g_frameMsAvg.load(std::memory_order_relaxed);
    const float costMs = g_pluginMsAvg.load(std::memory_order_relaxed);
    std::snprintf(line, sizeof(line),
                  "plugin %.2f ms  worst %.2f  hud %.2f  fps %.1f (mod costs "
                  "%.2f)  hand-backs %u  filtered %u",
                  costMs, g_pluginMsWorst.load(std::memory_order_relaxed),
                  g_pluginMsHud.load(std::memory_order_relaxed),
                  fpsFromFrameMs(frameMs), fpsLostTo(frameMs, costMs),
                  hoodCamHandBacks(), hoodCamFilteredFrames());
    drawText(line, 0.032f, 0.148f, 0.011f,
             g_pluginMsWorst.load(std::memory_order_relaxed) > 5.0f ? 0xFF6B6BFF
                                                                    : 0x9BE8B0FF,
             0);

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
        std::snprintf(
            line, sizeof(line), "%s %s  x %+.3f  y %+.3f  size %.2f  rot %+.1f",
            hudStyleName(style) != nullptr ? hudStyleName(style) : "-",
            devEditName(style, target), slot->x, slot->y, slot->size,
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

// In dev mode the nudging keys describe one car: with the camera live, they edit
// that model's saved placement and write it to the ini, so tuning the car you are
// sitting in tunes that car and nothing else. With no camera on they edit the
// global default, which is what a model nobody has tuned uses.
void adjustHoodOffset(int axis, float delta) {
    drivingoverhaul::CameraOffsets offsets{
        g_hoodOffsetForward.load(std::memory_order_relaxed),
        g_hoodOffsetSide.load(std::memory_order_relaxed),
        g_hoodOffsetUp.load(std::memory_order_relaxed)};

    const std::uint32_t model = hoodCamModel();
    if (g_hoodCamActive && model != 0) {
        const CameraKind kind = hoodCamKind();
        // The view's own starting point, not the bonnet's global offsets: a chase
        // camera nudged from 0.05 m forward sits on the roof of the car.
        offsets = cameraOffsetsFor(
            g_cameraBook, model, kind,
            defaultPlacement(kind, offsets,
                             g_followDistance.load(std::memory_order_relaxed)));
        if (axis == 0)
            offsets.forward += delta;
        else if (axis == 1)
            offsets.side += delta;
        else
            offsets.up += delta;
        const CameraOffsets clamped = clampCameraOffsets(offsets);
        const bool unchanged =
            setCameraOffsets(g_cameraBook, model, kind, clamped);
        if (!unchanged) {
            char message[160];
            std::snprintf(message, sizeof(message),
                          "Driving Overhaul: camera model 0x%08X now %.2f, %.2f, "
                          "%.2f",
                          model, clamped.forward, clamped.side, clamped.up);
            logLine(message);
            g_configDirty.store(true, std::memory_order_relaxed);
        }
        return;
    }

    if (axis == 0) {
        offsets.forward += delta;
        g_hoodOffsetForward.store(clampValue(offsets.forward, -1.0f, 3.0f),
                                  std::memory_order_relaxed);
    } else if (axis == 1) {
        offsets.side += delta;
        g_hoodOffsetSide.store(clampValue(offsets.side, -1.0f, 1.0f),
                               std::memory_order_relaxed);
    } else {
        offsets.up += delta;
        g_hoodOffsetUp.store(clampValue(offsets.up, -0.5f, 1.5f),
                             std::memory_order_relaxed);
    }
    g_configDirty.store(true, std::memory_order_relaxed);
}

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

void adjustDevRotation(float delta) {
    const int style = g_hudStyle.load(std::memory_order_relaxed);
    Placement* slot =
        devEditSlot(style, g_lampEditTarget.load(std::memory_order_relaxed));
    if (slot == nullptr)
        return;

    slot->rot = clampValue(slot->rot + delta, -180.0f, 180.0f);
    g_configDirty.store(true);
}

void adjustDevSize(float delta) {
    const int style = g_hudStyle.load(std::memory_order_relaxed);
    Placement* slot =
        devEditSlot(style, g_lampEditTarget.load(std::memory_order_relaxed));
    if (slot == nullptr)
        return;

    slot->size = clampValue(slot->size + delta, 0.40f, 3.00f);
    g_configDirty.store(true);
}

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

Placement* devEditSlot(int style, int target) {
    switch (target) {
    case kEditGear:
        if (style == kStyleAmg || style == kStyleAmg2 || style == kStyleAudi)
            return &g_devOffset[kSlotGear][style];
        return nullptr;
    case kEditClock:
        if (style == kStyleAmg2 || style == kStyleCluster ||
            style == kStyleTwin || style == kStyleAudi)
            return &g_devOffset[kSlotClock][style];
        return nullptr;
    case kEditSpeed:
        return style == kStyleAmg2 || style == kStyleAudi
                   ? &g_devOffset[kSlotSpeed][style]
                   : nullptr;
    case kEditBrake:
        return style == kStyleAmg2 ? &g_devOffset[kSlotBrake][style] : nullptr;
    case kEditFuel:
        if (style == kStyleAmg || style == kStyleAmg2 || style == kStyleAudi)
            return &g_devOffset[kSlotFuel][style];
        return nullptr;
    case kEditEngine:
        // Every style that draws lamps draws this one, and the light is the one
        // item whose place depends most on the driver's taste, so it is always
        // selectable rather than gated on a style list.
        return &g_devOffset[kSlotEngine][style];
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

const char* devEditName(int style, int target) {
    // The TT cluster's moving item is a fill along a printed scale, so calling it
    // "needle 1" in the overlay would send the driver looking for a needle.
    if (style == kStyleAudi && target == kEditNeedle1)
        return "tacho arc";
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
    case kEditEngine:
        return "engine light";
    default:
        return "TC";
    }
}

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
    case kStyleAudi:
        // One arc, no needles: needle 1 is the tacho fill, because hubs and radii
        // are what a needle slot carries.
        return 1;
    default:
        return 0;
    }
}

bool styleDrawsAssistLamps(int style) {
    return style == kStyleImage || style == kStyleCluster ||
           style == kStyleTwin || style == kStyleAmg2 || style == kStyleAudi;
}

}  // namespace drivingoverhaul
