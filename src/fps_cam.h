#pragma once

#include <atomic>

namespace drivingoverhaul {

// The first-person experiment: ask the game for its own first-person vehicle
// view from inside this plugin, and report whether it takes. Two undocumented
// calls are in the running, so the log decides which one works instead of a
// guess. Script thread only.
void updateFpsCam(bool seated);

// True while the game's own first-person view is on, i.e. while the two numbers
// below are being fed to it.
bool fpsCamOn();

// Walks one of the two undocumented numbers (0 or 1) by DELTA and applies it on
// the next tick, with the gameplay camera position logged before and after. That
// comparison is the whole experiment: a number that moves the camera is a seat
// adjustment, a number that does nothing is a dead end.
void nudgeFpsParam(int index, float delta);

// The two numbers as they stand, for the log line.
void fpsParamText(char* out, int capacity);

}  // namespace drivingoverhaul

// Set by the key handler, consumed by the script fiber.
extern std::atomic<bool> g_fpsCamRequest;
