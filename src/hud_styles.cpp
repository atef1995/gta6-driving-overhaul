#include "hud_styles.h"

#include "assists.h"
#include "hud_dial.h"
#include "hud_draw.h"
#include "hud_layout.h"
#include "plugin_state.h"
#include "hud_text.h"
#include "launch_control.h"
#include "natives.h"  // drawText/drawRect/drawImage/logLine

#include <cmath>
#include <cstdio>

// The eight HUD styles and the dispatcher. Each style is a function so the
// dispatcher can be a table indexed by the style constant; the artwork, needles,
// chips and text helpers all come from src/hud_draw.cpp, and the values they show
// come from src/plugin_state.h.
namespace drivingoverhaul {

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

    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
    const float speedMs = g_telemetrySpeed.load(std::memory_order_relaxed);
    const bool metric = useMetricSpeed();
    const float speed = metric ? speedMs * 3.6f : speedMs * 2.23694f;

    const uint32_t accent =
        mode == kModeManual ? 0x00B4FFFF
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

    constexpr float kAspect = kDialAspect;
    constexpr float kStart = 140.0f;
    constexpr float kSweep = 260.0f;

    const float cx = x + w * 0.5f;
    const float cy = y + 0.092f;
    const float ry = 0.076f;
    const float rx = ry / kAspect;

    auto angleAt = [&](float t) {
        return (kStart + t * kSweep) * kPi / 180.0f;
    };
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
        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
            const float a =
                2.0f * kPi * static_cast<float>(i) / static_cast<float>(n);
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
    gearLabel(mode, engaged, first, gearKnown, GearFormat::FloorNumber,
              gearText, sizeof(gearText));

    drawStyledText(gearText, cx, y + 0.170f, 0.026f, 0xFFFFFFFF, 1, 2);

    char speedText[16] = {};
    std::snprintf(speedText, sizeof(speedText), "%.0f", speed);
    drawStyledText(speedText, cx, y + 0.198f, 0.0115f, 0xF2F6FFFF, 1, 3);
    drawStyledText(metric ? "KM/H" : "MPH", cx, y + 0.210f, 0.0060f, 0x93A1B2FF,
                   1, 3);

    drawTinyChip("TC", g_tcMode.load(std::memory_order_relaxed), x + 0.006f,
                 y + h - 0.021f, 0.034f,
                 g_tcCutting.load(std::memory_order_relaxed));
    drawTinyChip("SC", g_scMode.load(std::memory_order_relaxed), x + w - 0.040f,
                 y + h - 0.021f, 0.034f,
                 g_scCutting.load(std::memory_order_relaxed));

    const int launchState = g_launchState.load(std::memory_order_relaxed);
    if (launchState == static_cast<int>(LaunchState::Armed) ||
        launchState == static_cast<int>(LaunchState::Holding) ||
        launchState == static_cast<int>(LaunchState::Launched)) {
        drawStyledText("LC", cx, y + h - 0.0195f, 0.0062f,
                       launchState == static_cast<int>(LaunchState::Launched)
                           ? 0x32D74BFF
                           : 0xFF8C00FF,
                       1, 3);
    }
    // Check-engine lamp between the two chips: it belongs with the warning
    // lights, not floating on its own.
    drawEngineLampFor(kStyleGauge, x + 0.050f, y + h - 0.023f, 0.013f, false,
                      1.0f);
}

// The picture dial: artwork supplies the scale, ticks and numbers, so the plugin
// only blits it once a frame and draws the needle over the printed 0-300 km/h
// sweep, with the digits in the artwork's own LCD window. A missing file falls
// back to the drawn gauge instead of an empty panel.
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
            logLine(
                "Driving Overhaul: Image style has no texture, nothing drawn");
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

    constexpr float kAspect = kDialAspect;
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
    const ScaledPlacement needlePlace =
        scaledPlacement(g_devOffset[kSlotNeedle1][kStyleImage], scale);
    const float hubX = x + w * 0.49740f + needlePlace.x;
    const float hubY = y + hImg * 0.49089f + needlePlace.y;
    const float radius = w * 0.360f * needlePlace.size;
    const float angle = dialNeedleAngle(kmh);

    drawGaugeNeedle(poly, hubX, hubY, radius, angle, w * 0.0600f);

    // Read like a real BMW cluster: D in normal, S in sport, and the gear number
    // in front of an M when you are shifting yourself.
    char gearText[8] = {};
    gearLabel(mode, engaged, first, gearKnown, GearFormat::DriveMode, gearText,
              sizeof(gearText));
    const float lcdY = y + hImg * 0.760f;
    drawStyledText(gearText, x + w * 0.375f, lcdY, 0.0135f, 0xFFC078FF, 1, 3);

    // The LCD is otherwise empty, so a TC or SC there is the closest thing this
    // dial has to a warning light: it appears while that assist is cutting and
    // blinks with the lamp, and stays put as "TC OFF" when the player turned the
    // assist off, which is the one state worth knowing at a glance.
    const unsigned long long nowMs = GetTickCount64();
    auto lcdLamp = [&](const char* name, int assistMode, bool cutting,
                       float atX) {
        const AssistTag tag = assistTag(assistModeFromInt(assistMode), cutting);
        if (!tag.visible)
            return;
        const ScaledPlacement lamp =
            scaledPlacement(lampOffsetFor(name, kStyleImage), scale);
        char label[12] = {};
        std::snprintf(label, sizeof(label), tag.off ? "%s OFF" : "%s", name);
        const bool flash = lampFlashOn(nowMs);
        drawStyledText(label, x + w * atX + lamp.x,
                       lcdY + (tag.off ? 0.0022f : 0.0015f) + lamp.y,
                       (tag.off ? 0.0058f : 0.0072f) * lamp.size,
                       assistTagColour(tag, flash), 1, 3);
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
    if (launchState == static_cast<int>(LaunchState::Armed) ||
        launchState == static_cast<int>(LaunchState::Holding) ||
        launchState == static_cast<int>(LaunchState::Launched)) {
        drawText("LC", x + w * 0.500f, y + hImg * 0.716f, 0.0078f,
                 launchState == static_cast<int>(LaunchState::Launched)
                     ? 0x32D74BFF
                     : 0xFF8C00FF,
                 1);
    }
    // Check-engine lamp in the LCD, right of the SC tag, on the same baseline.
    drawEngineLampFor(kStyleImage, x + w * 0.750f, lcdY + 0.0016f, 0.0085f,
                      false, scale);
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
            logLine("Driving Overhaul: Cluster style has no texture, nothing "
                    "drawn");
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
    constexpr float kAspect = kDialAspect;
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
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[slot][kStyleCluster], scale);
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
           scaleAngle(kClusterSpeed, mph), 0.0016f, 0.0200f);

    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
    needle(kSlotNeedle2, 0.81930f, 0.38740f, 0.160f,
           scaleAngle(kClusterRpm, rpm * kClusterRpmMax), 0.0016f, 0.0200f);

    // Fuel gauge on the left. Coolant has no source on this build and this
    // artwork prints its temperature scale inside the tacho, so no needle there.
    const float fuel = g_fuelLevel.load(std::memory_order_relaxed);
    if (fuel >= 0.0f)
        needle(kSlotNeedle3, 0.11380f, 0.38740f, 0.095f,
               scaleAngle(kClusterFuel, fuel), 0.0011f, 0.0120f);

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
    gearLabel(mode, engaged, first, gearKnown, GearFormat::DriveMode, gearText,
              sizeof(gearText));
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
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[kSlotClock][kStyleCluster], scale);
        drawStyledText(clockText, x + w * 0.450f + place.x,
                       y + hImg * 0.912f + place.y, 0.010f * place.size,
                       0xFFC078FF, 1, 3);
    }

    auto assistLabel = [&](const char* name, int assistMode, bool cutting,
                           float atX) {
        const AssistTag tag = assistTag(assistModeFromInt(assistMode), cutting);
        if (!tag.visible)
            return;
        const ScaledPlacement lamp =
            scaledPlacement(lampOffsetFor(name, kStyleCluster), scale);
        char label[12] = {};
        std::snprintf(label, sizeof(label), tag.off ? "%s OFF" : "%s", name);
        const bool flash = lampFlashOn(nowMs);
        // Same baseline as the gear and the fuel percentage: the middle block of
        // the strip sits at the same height as its two end blocks.
        drawStyledText(label, x + w * atX + lamp.x, y + hImg * 0.885f + lamp.y,
                       0.0075f * lamp.size, assistTagColour(tag, flash), 1, 3);
    };
    assistLabel("TC", g_tcMode.load(std::memory_order_relaxed),
                g_tcCutting.load(std::memory_order_relaxed), 0.420f);
    assistLabel("SC", g_scMode.load(std::memory_order_relaxed),
                g_scCutting.load(std::memory_order_relaxed), 0.520f);
    // Check-engine lamp on the strip, right of the SC tag.
    drawEngineLampFor(kStyleCluster, x + w * 0.620f, y + hImg * 0.872f,
                      hImg * 0.030f, true, scale);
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

    constexpr float kAspect = kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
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
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[slot][kStyleTwin], scale);
        const float hubX = originX + dialW * hubFx + place.x;
        const float hubY = y + dialH * hubFy + place.y;
        (void)halfWidth;
        (void)hubFrac;
        drawGaugeNeedle(poly, hubX, hubY, dialW * lengthFrac * place.size,
                        angle, dialW * 0.0600f);
    };

    const float kmh = g_telemetrySpeed.load(std::memory_order_relaxed) * 3.6f;
    needle(kSlotNeedle1, leftX, 0.49960f, 0.49520f, 0.360f,
           dialNeedleAngle(kmh), 0.0022f, 0.0600f);

    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
    needle(kSlotNeedle2, rightX, 0.49960f, 0.49520f, 0.350f,
           scaleAngle(kClusterRpm, rpm * kClusterRpmMax), 0.0022f, 0.0620f);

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
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[kSlotClock][kStyleTwin], scale);
        drawStyledText(clockText, rightX + dialW * 0.500f + place.x,
                       y + dialH * 0.815f + place.y,
                       0.0135f * scale * place.size, 0xFFC078FF, 1, 3);
    }

    // The speedometer's LCD carries what the single Image style carries: the
    // drive mode and gear, then TC and SC, lit only while they are cutting and
    // reading "TC OFF" / "SC OFF" when switched off.
    const int mode = g_mode.load(std::memory_order_relaxed);
    char gearText[8] = {};
    gearLabel(mode, engaged, first, gearKnown, GearFormat::DriveMode, gearText,
              sizeof(gearText));
    const float lcdY = y + dialH * 0.760f;
    drawStyledText(gearText, leftX + dialW * 0.375f, lcdY, 0.0155f * scale,
                   0xFFC078FF, 1, 3);

    const unsigned long long nowMs = GetTickCount64();
    auto lcdLamp = [&](const char* name, int assistMode, bool cutting,
                       float atX) {
        const AssistTag tag = assistTag(assistModeFromInt(assistMode), cutting);
        if (!tag.visible)
            return;
        const ScaledPlacement lamp =
            scaledPlacement(lampOffsetFor(name, kStyleTwin), scale);
        char label[12] = {};
        std::snprintf(label, sizeof(label), tag.off ? "%s OFF" : "%s", name);
        const bool flash = lampFlashOn(nowMs);
        drawStyledText(label, leftX + dialW * atX + lamp.x,
                       lcdY + 0.0015f + lamp.y, 0.0072f * scale * lamp.size,
                       assistTagColour(tag, flash), 1, 3);
    };
    lcdLamp("TC", g_tcMode.load(std::memory_order_relaxed),
            g_tcCutting.load(std::memory_order_relaxed), 0.545f);
    lcdLamp("SC", g_scMode.load(std::memory_order_relaxed),
            g_scCutting.load(std::memory_order_relaxed), 0.655f);
    // Check-engine lamp in the left LCD, right of the SC tag.
    drawEngineLampFor(kStyleTwin, leftX + dialW * 0.750f, lcdY + 0.0016f,
                      0.0085f * scale, true, scale);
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
            logLine(
                "Driving Overhaul: AMG style has no texture, nothing drawn");
        }
        return;
    }

    constexpr float kImageAspect = 2.0941f;  // 1024 x 489
    constexpr float kAspect = kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
    const float w = 0.40f * scale;
    const float hImg = w * kAspect / kImageAspect;
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), w, hImg);
    drawImage(texture, anchor.x, anchor.y, w, hImg, 1.0f);

    const float kmh = g_telemetrySpeed.load(std::memory_order_relaxed) * 3.6f;
    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);

    // Both dials share one centre height and one radius in the artwork, so only
    // the horizontal centre and the scale differ between them.
    // The artwork prints a 0-1 fuel bar along the speedo's lower-left bezel;
    // fill it from the live level before the needles go over it.
    const float fuelLevel = g_fuelLevel.load(std::memory_order_relaxed);
    if (fuelLevel >= 0.0f) {
        const float level = clampValue(fuelLevel, 0.0f, 1.0f);
        const ScaledPlacement bar =
            scaledPlacement(g_devOffset[kSlotFuel][kStyleAmg], scale);
        const float start = 207.1f + bar.rot;
        drawArcFill(poly, anchor.x + w * 0.2383f + bar.x,
                    anchor.y + hImg * 0.4990f + bar.y, w * 0.205f * bar.size,
                    w * 0.013f, start, start + (152.0f - 207.1f) * level,
                    level < 0.15f ? 0xFF3B30FF : 0xFFC078FF);
    }

    auto needle = [&](int slot, float hubFx, float angle) {
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[slot][kStyleAmg], scale);
        drawGaugeNeedle(poly, anchor.x + w * hubFx + place.x,
                        anchor.y + hImg * 0.4990f + place.y,
                        w * 0.195f * place.size, angle, w * 0.020f);
    };
    needle(kSlotNeedle1, 0.2383f, scaleAngle(kAmgSpeed, kmh));
    needle(kSlotNeedle2, 0.7607f, scaleAngle(kAmgRpm, rpm * kAmgRpmMax));

    // The artwork has no LCD, so the gear field every other picture style shows
    // (D / S / M1 — the drive mode and the gear in one readout) is drawn inside
    // the tacho face, under the hub where the needle sweeps but cannot hide it.
    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    char gearText[8] = {};
    gearLabel(mode, engaged, first, engaged >= 0 && first >= 0,
              GearFormat::DriveMode, gearText, sizeof(gearText));
    const ScaledPlacement gearSlot =
        scaledPlacement(g_devOffset[kSlotGear][kStyleAmg], scale);
    drawStyledText(gearText, anchor.x + w * 0.7607f + gearSlot.x,
                   anchor.y + hImg * 0.6000f + gearSlot.y,
                   0.028f * scale * gearSlot.size, 0xFFC078FF, 1, 3);
    // The AMG artwork has no lamp row: the light sits on the speedo face above
    // the printed fuel bar, where nothing else is printed.
    drawEngineLampFor(kStyleAmg, anchor.x + w * 0.120f,
                      anchor.y + hImg * 0.700f, w * 0.055f, true, scale);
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
            logLine(
                "Driving Overhaul: AMG2 style has no texture, nothing drawn");
        }
        return;
    }

    constexpr float kImageAspect = 2.6877f;  // 1024 x 381
    constexpr float kAspect = kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
    const float w = 0.40f * scale;
    const float hImg = w * kAspect / kImageAspect;
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), w, hImg);
    drawImage(texture, anchor.x, anchor.y, w, hImg, 1.0f);

    const float kmh = g_telemetrySpeed.load(std::memory_order_relaxed) * 3.6f;
    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);

    // Both dials print a small hub ring, so the needle goes on bare: a drawn cap
    // would sit a few pixels off the printed one and read as a wobbly pivot.
    // Fuel bar on the lower-left bezel, filled from the live level; the needles
    // are drawn after so a needle crossing it stays readable.
    const float fuelLevel = g_fuelLevel.load(std::memory_order_relaxed);
    if (fuelLevel >= 0.0f) {
        const float level = clampValue(fuelLevel, 0.0f, 1.0f);
        const ScaledPlacement bar =
            scaledPlacement(g_devOffset[kSlotFuel][kStyleAmg2], scale);
        const float start = 197.0f + bar.rot;
        drawArcFill(poly, anchor.x + w * 0.1956f + bar.x,
                    anchor.y + hImg * 0.4614f + bar.y, w * 0.170f * bar.size,
                    w * 0.011f, start, start + (148.0f - 197.0f) * level,
                    level < 0.15f ? 0xFF3B30FF : 0xFFC078FF);
    }

    auto needle = [&](int slot, float hubFx, float hubFy, float angle) {
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[slot][kStyleAmg2], scale);
        const float radius = w * 0.142f * place.size;
        drawNeedlePoly(poly, anchor.x + w * hubFx + place.x,
                       anchor.y + hImg * hubFy + place.y, radius, angle,
                       radius * 0.055f);
    };
    needle(kSlotNeedle1, 0.1956f, 0.4614f, scaleAngle(kAmg2Speed, kmh));
    needle(kSlotNeedle2, 0.8233f, 0.5155f,
           scaleAngle(kAmg2Rpm, rpm * kAmgRpmMax));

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
        gearLabel(mode, engaged, first, true, GearFormat::DriveMode, gearText,
                  sizeof(gearText));
        const ScaledPlacement gear =
            scaledPlacement(g_devOffset[kSlotGear][kStyleAmg2], scale);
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
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[kSlotClock][kStyleAmg2], scale);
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
                      g_telemetrySpeed.load(std::memory_order_relaxed) * 3.6f);
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[kSlotSpeed][kStyleAmg2], scale);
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
        const ScaledPlacement place =
            scaledPlacement(g_devOffset[kSlotBrake][kStyleAmg2], scale);
        const float lampX = anchor.x + w * 0.610f + place.x;
        const float lampY = anchor.y + hImg * 0.340f + place.y;
        const float lampH = 0.0230f * scale * place.size;
        // The (P) artwork: full brightness with the handbrake on, dimmed while
        // it is off rather than vanishing, because the reference screen keeps the
        // lamp visible in the row.
        if (!drawLampImage(handbrakeTexture(), lampX, lampY, lampH,
                           192.0f / 144.0f, brakeOn ? 1.0f : 0.28f)) {
            drawStyledText("P", lampX, lampY + lampH * 0.25f,
                           0.0130f * scale * place.size,
                           brakeOn ? 0xFF3B30FF : 0x7A3430FF, 2, 3);
        }
    }

    const unsigned long long nowMs = GetTickCount64();
    auto screenLamp = [&](const char* name, int assistMode, bool cutting,
                          float atX) {
        const AssistTag tag = assistTag(assistModeFromInt(assistMode), cutting);
        if (!tag.visible)
            return;
        char label[12] = {};
        std::snprintf(label, sizeof(label), tag.off ? "%s OFF" : "%s", name);
        const bool flash = lampFlashOn(nowMs);
        const uint32_t colour =
            assistTagColour(tag, flash, kLampOffColourBright);
        const ScaledPlacement offset =
            scaledPlacement(lampOffsetFor(name, kStyleAmg2), scale);
        drawStyledText(label, anchor.x + w * atX + offset.x,
                       anchor.y + hImg * 0.150f + offset.y,
                       0.0112f * scale * offset.size, colour, 1, 3);
    };
    screenLamp("TC", g_tcMode.load(std::memory_order_relaxed),
               g_tcCutting.load(std::memory_order_relaxed), 0.408f);
    screenLamp("SC", g_scMode.load(std::memory_order_relaxed),
               g_scCutting.load(std::memory_order_relaxed), 0.468f);
    // Check-engine lamp on the screen, right of the SC tag.
    drawEngineLampFor(kStyleAmg2, anchor.x + w * 0.600f,
                      anchor.y + hImg * 0.146f, hImg * 0.048f, false, scale);
}


// The TT-style cluster: one wide picture whose tacho scale is printed and has no
// needle, so the revs are drawn as a fill along that printed arc. The hub sits
// below the visible screen (that is what gives the arc its shallow, wide feel),
// which is why the fill is clipped to the artwork's own face and why the numbers
// were measured rather than guessed.
void drawAudiHud() {
    const DrawLineFn line = drawLineProc();
    const DrawPolyFn poly = drawPolyProc();
    const int texture = audiTexture();
    if (texture < 0 || line == nullptr || poly == nullptr) {
        static bool loggedAudi = false;
        if (!loggedAudi) {
            loggedAudi = true;
            logLine("Driving Overhaul: TT style has no texture, nothing drawn");
        }
        return;
    }

    constexpr float kImageAspect = 1200.0f / 543.0f;
    constexpr float kAspect = kDialAspect;
    const float scale =
        clampValue(g_twinScale.load(std::memory_order_relaxed), 0.50f, 1.50f);
    const float w = 0.34f * scale;
    const float hImg = w * kAspect / kImageAspect;
    const HudAnchor anchor =
        hudAnchor(g_twinCorner.load(std::memory_order_relaxed), w, hImg);
    drawImage(texture, anchor.x, anchor.y, w, hImg, 1.0f);

    // The arc has its own placement (needle 1, because a needle slot is a hub plus
    // a length): x/y move the hub, size scales the radius, rot turns the sweep.
    const ScaledPlacement arcPlace =
        scaledPlacement(g_devOffset[kSlotNeedle1][kStyleAudi], scale);
    const float hubX = anchor.x + w * drivingoverhaul::kAudiHubX + arcPlace.x;
    const float hubY =
        anchor.y + hImg * drivingoverhaul::kAudiHubY + arcPlace.y;
    const float radius = w * drivingoverhaul::kAudiRadius * arcPlace.size;

    // Revolutions on the printed scale: the artwork reads RPM x 1000, so the arc
    // wants the absolute engine speed, not the share of redline the other styles
    // use. Clamped to the scale, and red from 9 where the artwork prints red.
    const float rpmThousands =
        clampValue(g_telemetryRpmAbs.load(std::memory_order_relaxed) / 1000.0f,
                   0.0f, 10.0f);
    auto degOf = [&](float value) {
        return drivingoverhaul::scaleAngle(drivingoverhaul::kAudiRpm, value) *
                   57.29578f +
               90.0f + arcPlace.rot;
    };
    const float arcStart = degOf(0.0f);
    const float arcNow = degOf(rpmThousands);
    // Sits on the printed arc line, just outside the digits, so the fill sweeps
    // without masking the numbers it is measured against.
    const float arcRadius = radius + w * 0.0150f;
    const float thickness = w * 0.0080f;
    if (arcNow - arcStart > 0.4f) {
        drawArcFill(poly, hubX, hubY, arcRadius, thickness, arcStart, arcNow,
                    rpmThousands > drivingoverhaul::kAudiRedline ? 0xFF3B30FF
                                                                 : 0xE8ECF1FF);
        // A marker on the leading edge, so the fill reads as a pointer and not as
        // a progress bar.
        drawArcFill(poly, hubX, hubY, arcRadius, thickness * 1.9f,
                    arcNow - 1.2f, arcNow + 0.2f, 0xFFFFFFFF);
    }

    // Speed and its unit in the empty centre of the face, where the real cluster
    // puts them, plus the gear underneath.
    const bool metric = useMetricSpeed();
    const float speedMs = g_telemetrySpeed.load(std::memory_order_relaxed);
    const float speed = metric ? speedMs * 3.6f : speedMs * 2.23694f;
    char speedText[16] = {};
    std::snprintf(speedText, sizeof(speedText), "%.0f", speed);
    const ScaledPlacement speedPlace =
        scaledPlacement(g_devOffset[kSlotSpeed][kStyleAudi], scale);
    drawStyledText(speedText, anchor.x + w * 0.470f + speedPlace.x,
                   anchor.y + hImg * 0.480f + speedPlace.y,
                   0.050f * scale * speedPlace.size, 0xFFFFFFFF, 1, 3);
    // The unit sits beside the number on the same baseline, not under it: the
    // digits are centre-aligned, so a fixed gap to the right reads as one block
    // however many digits the speed has.
    drawStyledText(metric ? "KM/H" : "MPH",
                   anchor.x + w * (0.470f + 0.058f) + speedPlace.x,
                   anchor.y + hImg * (0.480f + 0.018f) + speedPlace.y,
                   0.0125f * scale * speedPlace.size, 0x93A1B2FF, 0, 3);

    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    char gearText[8] = {};
    gearLabel(mode, engaged, first, engaged >= 0 && first >= 0,
              GearFormat::DriveMode, gearText, sizeof(gearText));
    const ScaledPlacement gearPlace =
        scaledPlacement(g_devOffset[kSlotGear][kStyleAudi], scale);
    drawStyledText(gearText, anchor.x + w * 0.470f + gearPlace.x,
                   anchor.y + hImg * 0.630f + gearPlace.y,
                   0.0150f * scale * gearPlace.size, 0xFFC078FF, 1, 3);

    // Fuel: the right-hand gauge prints 00 at 180 degrees and 100 at 25, so the
    // fill runs back the way the dial reads as the tank empties.
    const float fuelLevel = g_fuelLevel.load(std::memory_order_relaxed);
    if (fuelLevel >= 0.0f) {
        const float level = clampValue(fuelLevel, 0.0f, 1.0f);
        const ScaledPlacement fuelPlace =
            scaledPlacement(g_devOffset[kSlotFuel][kStyleAudi], scale);
        const float fuelStart =
            drivingoverhaul::kAudiFuelEmptyDeg + fuelPlace.rot;
        const float fuelDeg = fuelStart + (drivingoverhaul::kAudiFuelFullDeg -
                                           drivingoverhaul::kAudiFuelEmptyDeg) *
                                              level;
        const float fuelX = anchor.x + w * 0.8550f + fuelPlace.x;
        const float fuelY = anchor.y + hImg * 0.5300f + fuelPlace.y;
        drawArcFill(poly, fuelX, fuelY, w * 0.0330f * fuelPlace.size,
                    w * 0.0040f, fuelStart, fuelDeg,
                    level < 0.12f ? 0xFF3B30FF : 0xFFC078FF);
    }

    // Clock in the small LCD at the right, where the artwork prints the trip.
    char clockText[16] = {};
    formatClock(clockText, sizeof(clockText));
    const ScaledPlacement clockPlace =
        scaledPlacement(g_devOffset[kSlotClock][kStyleAudi], scale);
    drawStyledText(clockText, anchor.x + w * 0.8720f + clockPlace.x,
                   anchor.y + hImg * 0.7280f + clockPlace.y,
                   0.0085f * scale * clockPlace.size, 0xE8ECF1FF, 1, 3);

    // TC and SC, as the compact chips the gauge uses: dim when the assist is
    // armed or off, bright amber while it is actually cutting. They live under the
    // TPMS panel with the check-engine light, which is where this cluster keeps
    // its warnings - the printed face has no lamp row of its own.
    // One column, TC under SC: a warning panel reads top to bottom, and a stack
    // is what the driver asked for. The step is a chip height in window-height
    // units, because that is what the chip's own height is measured in - nudging
    // either one still works through its own slot.
    const float chipX = anchor.x + w * 0.1400f;
    const float chipY = anchor.y + hImg * 0.5900f;
    // The chip's height, edge, insets and text are constants in window fractions,
    // so they are scaled by hand or the chips stay the same size while the cluster
    // grows around them. The stacking step follows the same height.
    const float uiScale = scale / kPlacementReferenceScale;
    AssistChipMetrics chipMetrics = kTinyChipMetrics;
    chipMetrics.height *= uiScale;
    chipMetrics.edge *= uiScale;
    chipMetrics.inset *= uiScale;
    chipMetrics.textTop *= uiScale;
    chipMetrics.textSize *= uiScale;
    const float chipStep = kTinyChipMetrics.height * 1.25f * uiScale;
    auto assistChip = [&](const char* name, int assistMode, bool cutting,
                          float baseY) {
        const ScaledPlacement lamp =
            scaledPlacement(lampOffsetFor(name, kStyleAudi), scale);
        drawAssistChip(name, assistMode, chipX + lamp.x, baseY + lamp.y,
                       w * 0.0300f * lamp.size, cutting, chipMetrics);
    };
    assistChip("SC", g_scMode.load(std::memory_order_relaxed),
               g_scCutting.load(std::memory_order_relaxed), chipY - chipStep);
    assistChip("TC", g_tcMode.load(std::memory_order_relaxed),
               g_tcCutting.load(std::memory_order_relaxed), chipY);

    // Check-engine light in the TPMS panel: it is the one empty LCD on the face,
    // and a warning that appears only when the engine is damaged belongs there.
    drawEngineLampFor(kStyleAudi, anchor.x + w * 0.1450f,
                      anchor.y + hImg * 0.4300f, w * 0.0180f, false, scale);
}

// One draw function per style, indexed by the style constant, so the menu's
// "does this style exist" check and the draw path cannot disagree: a retired
// style keeps its index as a null hole and the dispatcher skips it.
using HudStyleDraw = void (*)();

void drawBarHud() {
    const int mode = g_mode.load(std::memory_order_relaxed);
    const int engaged = g_telemetryGear.load(std::memory_order_relaxed);
    const int first = g_telemetryFirst.load(std::memory_order_relaxed);
    // A parked car with the engine off can leave the gear fields unavailable.
    // That is no reason to hide the whole dial: the needles still work, only the
    // gear letter is unknown.
    const bool gearKnown = engaged >= 0 && first >= 0;

    const float rpm =
        clampValue(g_telemetryRpm.load(std::memory_order_relaxed), 0.0f, 1.0f);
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

    const uint32_t accent =
        mode == kModeManual ? 0x00B4FFFF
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
        launchState == static_cast<int>(LaunchState::Holding) ||
                launchState == static_cast<int>(LaunchState::Launched)
            ? 2
            : (launchState == static_cast<int>(LaunchState::Armed)
                   ? 1
                   : (launchState == static_cast<int>(LaunchState::Disabled) ||
                              launchState ==
                                  static_cast<int>(LaunchState::Cancelled)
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
    gearLabel(mode, engaged, first, gearKnown, GearFormat::FloorNumber,
              gearText, sizeof(gearText));

    drawText("GEAR", x + 0.014f, y + 0.037f, 0.008f, 0x93A1B2FF, 0);
    drawText(gearText, x + 0.014f, y + 0.045f, 0.048f, 0xFFFFFFFF, 0);

    char speedText[16] = {};
    std::snprintf(speedText, sizeof(speedText), "%.0f", speed);
    drawText(speedText, x + w - 0.014f, y + 0.040f, 0.024f, 0xFFFFFFFF, 2);
    drawText(metric ? "KM/H" : "MPH", x + w - 0.014f, y + 0.066f, 0.008f,
             0x93A1B2FF, 2);

    const int segments = 24;
    const float barX = x + 0.014f;
    const float barY = y + 0.102f;
    const float barW = w - 0.028f;
    const float gap = 0.0014f;
    float segmentW = (barW - gap * static_cast<float>(segments - 1)) /
                     static_cast<float>(segments);
    if (segmentW < 0.001f)
        segmentW = 0.001f;

    int lit = static_cast<int>(std::lround(rpm * static_cast<float>(segments)));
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
        drawRect(barX + static_cast<float>(i) * (segmentW + gap), barY,
                 segmentW, 0.010f, colour);
    }

    drawText("THR", barX, barY + 0.019f, 0.009f, 0x93A1B2FF, 0);
    const float throttleX = barX + 0.027f;
    const float throttleW = w - 0.055f;
    drawRect(throttleX, barY + 0.020f, throttleW, 0.008f, 0x33363CFF);
    drawRect(throttleX + 0.001f, barY + 0.021f, throttleW - 0.002f, 0.006f,
             0x000000FF);
    drawRect(throttleX + 0.001f, barY + 0.021f, (throttleW - 0.002f) * throttle,
             0.006f, 0x35D07FFF);
    // Check-engine lamp in the panel's bottom-right corner, clear of the chips
    // and the gear row.
    drawEngineLampFor(kStyleBar, x + w - 0.032f, y + h - 0.022f, 0.011f, false,
                      1.0f);
}

const HudStyleDraw kStyleDraws[] = {
    drawBarHud,      // 0 Bar
    nullptr,         // 1 retired
    drawGaugeHud,    // 2 Gauge
    drawImageGauge,  // 3 Image
    drawClusterHud,  // 4 Cluster
    drawTwinHud,     // 5 Twin
    drawAmgHud,      // 6 AMG
    drawAmg2Hud,     // 7 AMG2
    drawAudiHud,     // 8 TT cluster
};
static_assert(sizeof(kStyleDraws) / sizeof(kStyleDraws[0]) == kHudStyleCount,
              "one draw function per HUD style");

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
                      "hud style -> %d (files: %s | %s | %s | %s | %s)",
                      hudStyle, g_dialImagePath, g_clusterImagePath,
                      g_tachoImagePath, g_amgImagePath, g_amg2ImagePath);
        logLine(styleLine);
    }

    if (hudStyle < 0 || hudStyle >= kHudStyleCount)
        return;
    const HudStyleDraw draw = kStyleDraws[hudStyle];
    if (draw != nullptr)
        draw();
}

}  // namespace drivingoverhaul
