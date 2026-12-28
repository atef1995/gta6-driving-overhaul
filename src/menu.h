#pragma once

#include "natives.h"  // VhPad, drawRect/drawText, blockGameInput

namespace drivingoverhaul {

// The settings menu: seven tabs of stable item ids, the label/value rendering, the
// row actions, and both input paths (keyboard through the plugin's key handler,
// pad through here). Panel geometry and the row tables live in this module.
void drawMenu();

// Row actions. One implementation each, shared by Enter, the d-pad and the pad's
// A button, so the two input paths cannot drift apart.
void adjustMenuItem(int item, int direction);
void activateMenuItem(int item, bool fromPad);

// Pad control: B+A toggles the menu, the d-pad moves and changes, A activates.
void handleMenuPad(const VhPad& pad, bool seated);
void handleMenuPadToggle(const VhPad& pad, bool seated);

// Selection and tab movement, also used by the keyboard handler.
void moveMenuSelection(int delta);
void changeMenuTab(int delta);
int currentMenuItem();
int pageItemAt(int page, int index);

}  // namespace drivingoverhaul
