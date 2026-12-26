#pragma once

#include "hud_layout.h"

namespace drivingoverhaul {

// Draws the selected HUD style. Called once per script tick from the plugin's
// fiber; it returns immediately unless the HUD is on and the player is seated.
void drawHud();

}  // namespace drivingoverhaul
