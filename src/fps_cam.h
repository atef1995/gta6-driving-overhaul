#pragma once

#include <atomic>

namespace drivingoverhaul {

// The first-person experiment: ask the game for its own first-person vehicle
// view from inside this plugin, and report whether it takes. Two undocumented
// calls are in the running, so the log decides which one works instead of a
// guess. Script thread only.
void updateFpsCam(bool seated);

}  // namespace drivingoverhaul

// Set by the key handler, consumed by the script fiber.
extern std::atomic<bool> g_fpsCamRequest;
