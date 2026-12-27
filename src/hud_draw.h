#pragma once

#include <cstdint>

#include "vicehook_exports.h"

namespace drivingoverhaul {

// Text through ViceHook's font-capable call when the loader has it, otherwise the
// plain one. Every style draws through here so a missing export degrades to a
// different font, not to a missing readout.
void drawStyledText(const char* text, float px, float py, float size,
                    std::uint32_t colour, int align, int font);

// Where a picture HUD sits for a corner setting:
// 0 bottom right, 1 bottom left, 2 top right, 3 top left.
struct HudAnchor {
    float x;
    float y;
};
HudAnchor hudAnchor(int corner, float boxW, float boxH);

// Texture id for a HUD image, created once per path. -1 when the file is
// missing, which each style treats as "draw nothing".
int cachedTexture(int slot, const char* path);

// A dashboard-lamp chip: dim while armed, bright amber and blinking while the
// system is actually working. The two sizes below are the panel's and the
// gauge corner's, so one implementation covers both.
struct AssistChipMetrics {
    float height;
    float edge;     // accent stripe width
    float inset;    // text inset from either end
    float textTop;  // offset of the text inside the box
    float textSize;
};
inline constexpr AssistChipMetrics kAssistChipMetrics{0.018f, 0.0025f, 0.008f,
                                                      0.0030f, 0.0075f};
inline constexpr AssistChipMetrics kTinyChipMetrics{0.013f, 0.0020f, 0.005f,
                                                    0.0025f, 0.0055f};

void drawAssistChip(const char* name, int mode, float x, float y, float w,
                    bool intervening = false,
                    const AssistChipMetrics& metrics = kAssistChipMetrics);
void drawTinyChip(const char* name, int mode, float x, float y, float w,
                  bool intervening = false);

// One line per style entry: the texture id it resolved and the values the layout
// depends on, so a picture HUD that does not appear names the empty input.
void logStyleState(const char* style, int texture, int engaged, int first,
                   float speedMs, float rpm);

// An artwork lamp whose height is a window-height fraction; false when the
// texture is missing so the caller can fall back to a drawn glyph.
bool drawLampImage(int texture, float x, float y, float height, float aspect,
                   float opacity);

// The check-engine light. `showWhenHealthy` draws the unlit lamp on a printed
// cluster, where a real cluster always shows the bulb; a screen style passes
// false and the light only appears with the fault. `style` picks the dev-mode
// placement.
void drawEngineLampFor(int style, float baseX, float baseY, float height,
                       bool showWhenHealthy, float scale = 1.0f);

// Needle instrument drawn with ViceHook's polygon call: a tapered blade with a
// glow pass, a painted counterweight tail, and the instrument cap over the pivot.
// Every picture style goes through these three so they cannot drift apart.
void drawNeedlePoly(const DrawPolyFn poly, float hubX, float hubY, float radius,
                    float angle, float halfWidth);
void drawNeedleHub(const DrawPolyFn poly, float cx, float cy, float radiusX);
void drawArcFill(const DrawPolyFn poly, float cx, float cy, float radius,
                 float thickness, float fromDeg, float toDeg,
                 std::uint32_t colour);
void drawGaugeNeedle(const DrawPolyFn poly, float hubX, float hubY,
                     float radius, float angle, float capRadius);

}  // namespace drivingoverhaul
