#pragma once

namespace drivingoverhaul {

// Installs the gearbox update detour once the game image is mapped and the build
// and prologue match; removes it on plugin unload, because a detour into an
// unloaded module crashes the game.
bool installHook();
void removeHook();

}  // namespace drivingoverhaul

// Hook state the plugin shell polls: it retries the install on the first ticks
// and stops retrying after a refusal.
extern bool g_hookEnabled;
extern bool g_installFailed;
