#pragma once

// Layout state shared by the plugin shell and the HUD style component: the
// placement struct the picture styles are tuned through, the readout and style
// indices, and the live placement table.
//
// Declared at global scope on purpose. The plugin's state is a flat set of
// globals, and threading a context object through every draw helper would be a
// rename with no behavioural gain; the component reads these directly.

// Window-fraction offset from a style's own anchor, plus a size multiplier
// (text height, or needle length on the needle slots) and a rotation for the
// arcs. One per readout per style, so moving the cluster's lamp cannot move the
// Twin's.
struct Placement {
    float x = 0.0f;
    float y = 0.0f;
    float size = 1.0f;
    float rot = 0.0f;
};

// A placement already multiplied by the render scale. The artwork's own fractions
// are multiplied by the drawn width, so a tuned offset has to be too: otherwise a
// cluster that is resized slides every readout off the face it was aligned to.
// `size` and `rot` are left alone - size is a multiplier on an already scaled
// length, and rotation is degrees.
struct ScaledPlacement {
    float x = 0.0f;
    float y = 0.0f;
    float size = 1.0f;
    float rot = 0.0f;
};

// Every tuned offset in the INI was dialled in at the menu's default cluster size,
// so that is the reference it is expressed against: at the default nothing moves,
// and at any other size the offset grows or shrinks with the artwork around it.
inline constexpr float kPlacementReferenceScale = 0.75f;
inline constexpr float kMinPlacementScale = 0.05f;

inline ScaledPlacement scaledPlacement(const Placement& place, float scale) {
    // A corrupt or zero scale must not collapse every offset onto the anchor or
    // mirror it: clamp instead of trusting the setting.
    const float factor =
        scale < kMinPlacementScale ? kMinPlacementScale : scale;
    const float relative = factor / kPlacementReferenceScale;
    return ScaledPlacement{place.x * relative, place.y * relative, place.size,
                           place.rot};
}

// Readout slots, in the order the dev editor cycles them. kSlotBrake is the
// AMG2 parking-brake lamp (the name is historic).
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
// The check-engine warning light, drawn on every style that has lamps.
constexpr int kSlotEngine = 10;
constexpr int kSlotCount = 11;

// Drive-mode selectors as they are persisted and held in g_mode.
constexpr int kModeNormal = 0;
constexpr int kModeSport = 1;
constexpr int kModeManual = 2;

// The drive-mode names, so the HUD, the menu and the run log cannot disagree.
inline const char* driveModeName(int mode) {
    if (mode == kModeManual)
        return "Manual";
    return mode == kModeSport ? "Sport" : "Normal";
}

// Style indices. Index 1 is retired (it was the drawn Circular dial) and stays
// empty so every dev_*_<style> key in an existing INI keeps its meaning.
constexpr int kHudStyleCount = 9;
constexpr int kStyleBar = 0;
constexpr int kStyleRetired = 1;
constexpr int kStyleGauge = 2;
constexpr int kStyleImage = 3;
constexpr int kStyleCluster = 4;
constexpr int kStyleTwin = 5;
constexpr int kStyleAmg = 6;
constexpr int kStyleAmg2 = 7;
constexpr int kStyleAudi = 8;

// What the dev-mode placement editor can select.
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
constexpr int kEditEngine = 10;
constexpr int kEditCount = 11;

// The live placements, owned by the plugin and persisted through the settings
// table's dev_<slot>_<axis>_<style> keys.
extern Placement g_devOffset[kSlotCount][kHudStyleCount];

// A picture style's TC/SC lamp placement; the name is the chip's ("TC"/"SC").
inline const Placement& lampOffsetFor(const char* name, int style) {
    return g_devOffset[name[0] == 'S' ? kSlotSc : kSlotTc][style];
}
