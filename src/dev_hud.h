#pragma once

namespace drivingoverhaul {

// The dev-mode placement editor: an overlaid readout of the model hash and the
// hood/placement values, plus the keys that nudge the selected readout. Only
// drawn while dev mode is on.
void drawDevHud();

// Nudges for the keys the dev mode binds (U/J forward, H/K side, I/M up for the
// hood offsets; arrows and -/+ for the picture placements).
void adjustManualGear(int direction);
void adjustHoodOffset(int axis, float delta);
void adjustDevOffset(float dx, float dy);
void adjustDevRotation(float delta);
void adjustDevSize(float delta);
void cycleDevEditTarget();

}  // namespace drivingoverhaul
