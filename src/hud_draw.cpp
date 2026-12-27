#include "hud_draw.h"

#include "hud_dial.h"
#include "hud_layout.h"
#include "hud_text.h"
#include "plugin_state.h"
#include "natives.h"  // drawText/drawRect/createTexture/logLine

#include <cmath>
#include <cstdio>
#include <cstring>

namespace drivingoverhaul {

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

// Corner placement for a picture HUD. Margins keep the artwork clear of the
// screen edge.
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

// The picture dial: artwork supplies the scale, ticks and numbers, so the plugin
// only blits it once a frame and draws the needle over the printed sweep. A
// missing file logs once and leaves the style with nothing to draw.
int cachedTexture(int slot, const char* path) {
    static constexpr int kTextureSlots = 9;
    static int cached[kTextureSlots] = {-2, -2, -2, -2, -2, -2, -2, -2, -2};
    static char cachedPath[kTextureSlots][260] = {};
    if (slot < 0 || slot >= kTextureSlots)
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

void drawAssistChip(const char* name, int mode, float x, float y, float w,
                    bool intervening, const AssistChipMetrics& metrics) {
    const std::uint32_t accent = assistColour(mode);
    const bool lit =
        assistLamp(assistModeFromInt(mode), intervening) == AssistLamp::Active;
    const bool flash = lit && lampFlashOn(GetTickCount64());

    drawRect(x, y, w, metrics.height,
             lit ? (flash ? 0x4A3410FF : 0x2A1E0AFF) : 0x1A1E24FF);
    drawRect(x, y, metrics.edge, metrics.height, lit ? 0xFFC24BFF : accent);
    drawText(name, x + metrics.inset, y + metrics.textTop, metrics.textSize,
             lit ? 0xFFC24BFF : 0x93A1B2FF, 0);
    drawText(assistShortName(mode), x + w - metrics.inset, y + metrics.textTop,
             metrics.textSize, lit ? 0xFFFFFFFF : accent, 2);
}

// The gauge corner's smaller chip: same colours and labels, so two of them fit a
// narrower panel.
void drawTinyChip(const char* name, int mode, float x, float y, float w,
                  bool intervening) {
    drawAssistChip(name, mode, x, y, w, intervening, kTinyChipMetrics);
}

void logStyleState(const char* style, int texture, int engaged, int first,
                   float speedMs, float rpm) {
    char line[200] = {};
    std::snprintf(line, sizeof(line),
                  "%s: texture=%d gear=%d first=%d speed=%.1f rpm=%.2f", style,
                  texture, engaged, first, speedMs * 2.23694f, rpm);
    logLine(line);
}

// Orange needle with a soft glow and a short tail, the way the reference dial
// draws it: a rod of near-constant width that tapers only at the tip, over a dim
// wider pass that reads as glow.
// The check-engine light. The silhouette is the one every dashboard uses: a
// rectangular block with a raised head on top, an exhaust stub out of the left
// side and two feet under it. Drawn from five rectangles because the overlay has
// no sprite path for a glyph this size, and a texture per lamp would mean another
// file beside the .asi for something a handful of rects can say.
// One artwork lamp. `height` is a window-height fraction and the width follows
// from the image's own shape and the 16:9 window, the way every picture style
// sizes its dial. False when the texture is missing, so the caller can fall back
// to a drawn glyph instead of losing the light entirely.
bool drawLampImage(int texture, float x, float y, float height, float aspect,
                   float opacity) {
    if (texture < 0)
        return false;
    drawImage(texture, x, y, height * aspect / kDialAspect, height, opacity);
    return true;
}

void drawEngineLampFor(int style, float baseX, float baseY, float height,
                       bool showWhenHealthy, float scale) {
    const bool damaged = g_engineDamaged.load(std::memory_order_relaxed);
    // A screen style has nowhere to put an unlit lamp: it appears with the fault
    // and disappears with it. A printed cluster shows the lamp dark all the time,
    // the way a real cluster does, so the driver can see the bulb is there.
    if (!damaged && !showWhenHealthy)
        return;

    // The offset is tuned against the artwork, so it follows the cluster size the
    // same way the style's own fractions do.
    const ScaledPlacement place =
        scaledPlacement(g_devOffset[kSlotEngine][style], scale);
    const float h = height * place.size;
    const float x = baseX + place.x;
    const float y = baseY + place.y;
    constexpr float kIconAspect = 192.0f / 127.0f;  // engine_light*.png

    const int texture = damaged ? engineTexture() : engineOffTexture();
    if (drawLampImage(texture, x, y, h, kIconAspect, 1.0f))
        return;

    // Artwork missing: the same silhouette from rectangles, amber when lit and
    // grey when not, so the light still says what it means.
    const std::uint32_t colour = damaged ? 0xFFB020FF : 0x5F646BFF;
    drawRect(x + h * 0.10f, y + h * 0.42f, h * 0.78f, h * 0.40f, colour);
    drawRect(x + h * 0.26f, y + h * 0.20f, h * 0.26f, h * 0.24f, colour);
    drawRect(x + h * 0.30f, y + h * 0.09f, h * 0.09f, h * 0.12f, colour);
    drawRect(x - h * 0.04f, y + h * 0.52f, h * 0.15f, h * 0.14f, colour);
    drawRect(x + h * 0.16f, y + h * 0.80f, h * 0.56f, h * 0.09f, colour);
    drawRect(x + h * 0.87f, y + h * 0.50f, h * 0.12f, h * 0.16f, colour);
}

void drawNeedlePoly(const DrawPolyFn poly, float hubX, float hubY, float radius,
                    float angle, float halfWidth) {
    constexpr float kAspect = kDialAspect;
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
    auto blade = [&](float widen, std::uint32_t colour) {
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

// Cap over the pivot, drawn to the artwork's own cap size: rim, raised face and
// centre pin. It covers the printed cap, so a pixel or two of error in the hub
// fraction can never show as an off-centre needle.
void drawNeedleHub(const DrawPolyFn poly, float cx, float cy, float radiusX) {
    auto disc = [&](float radius, std::uint32_t colour) {
        float points[40] = {};
        for (std::size_t i = 0; i < 20; ++i) {
            const float a = 2.0f * kPi * static_cast<float>(i) / 20.0f;
            points[i * 2] = cx + std::cos(a) * radius;
            points[i * 2 + 1] = cy + std::sin(a) * radius * kDialAspect;
        }
        poly(points, 20, colour);
    };
    disc(radiusX, 0x0E1014FF);
    disc(radiusX * 0.86f, 0x1B1F25FF);
    disc(radiusX * 0.62f, 0x23282FFF);
    disc(radiusX * 0.07f, 0x424A54FF);
}

// Filled band between two angles, used for the fuel bar and the AMG2's arcs.
void drawArcFill(const DrawPolyFn poly, float cx, float cy, float radius,
                 float thickness, float fromDeg, float toDeg,
                 std::uint32_t colour) {
    constexpr float kAspect = kDialAspect;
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

void drawGaugeNeedle(const DrawPolyFn poly, float hubX, float hubY,
                     float radius, float angle, float capRadius) {
    drawNeedlePoly(poly, hubX, hubY, radius, angle, radius * 0.055f);
    drawNeedleHub(poly, hubX, hubY, capRadius);
}

}  // namespace drivingoverhaul
