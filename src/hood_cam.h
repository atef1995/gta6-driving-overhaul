#pragma once

#include <atomic>
#include <cstdint>

#include "camera_profiles.h"
#include "types.h"

namespace drivingoverhaul {

// The scripted hood camera: a real camera object placed from a vehicle bone, so
// it follows the car's heading and roll. The plugin shell owns the toggle and the
// lifecycle calls.
// Starts one of the two views: the bonnet (kCameraHood) or the seat
// (kCameraSeat). Both are the same script camera and the same aiming; only the
// placement differs, and the seat view has no bone to hang from.
bool startHoodCam(Entity vehicle, CameraKind kind);

// Which view the live camera shows. Only meaningful while one is on.
CameraKind hoodCamKind();
// Counts camera starts and stops. Starting one waits 400 ms for the game to
// prove the camera renders, so the frame that carries the switch is not a
// frame's worth of work and must not land in the cost readout.
unsigned long long hoodCamSwitches();
// Frames in which the game had taken the view back before we re-asserted it.
unsigned hoodCamHandBacks();
// Frames whose position or heading read was empty or impossible, so the last
// good one was reused.
unsigned hoodCamFilteredFrames();

// The game's own first-person switch, exposed so F6 can give the player back a
// normal view when something left it on. Script thread only.
void setGameFirstPersonMode(bool on);
bool gameFirstPersonMode();
void stopHoodCam();

// Stops the camera when the player got out, changed car or the vehicle is gone.
void keepHoodCam(Entity vehicle, bool seated);

// Update position and rotation while the camera is live. Must run on the script
// fiber, like every other native. `lookBack` turns the view a half turn about the
// car's up axis and mounts it on the rear lid; `yawTarget` is the free look the
// right stick asks for this frame, in radians, which the camera eases toward
// instead of snapping to.
void updateHoodCam(Entity vehicle, bool lookBack, float yawTarget);

// The vehicle model the live camera belongs to, or 0 when no camera is on. The
// dev-mode nudging keys edit that model's saved placement rather than the global
// one, so tuning a car tunes that car.
std::uint32_t hoodCamModel();

}  // namespace drivingoverhaul

// Set by the key handler, consumed by the fiber.
extern std::atomic<bool> g_hoodCamRequest;
// The seat view has its own key.
extern std::atomic<bool> g_seatCamRequest;
// The GoPro-inside-the-car view has its own key too.
extern std::atomic<bool> g_interiorCamRequest;
// The chase view, behind the car.
extern std::atomic<bool> g_followCamRequest;
// Set while the script camera is rendering; the log records it per row.
extern int g_hoodCam;
