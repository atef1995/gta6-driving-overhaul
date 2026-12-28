#pragma once

#include <cstdint>

#include "types.h"
#include "wheel_slip.h"

namespace drivingoverhaul {

// Reads shipped for the camera, telemetry and brake modules: the named engine
// fields when the loader exposes them, and the control-input natives otherwise.
bool readVehicleField(Entity vehicle, const char* name, float& out);

// Driver input overrides, used by launch control and the brake assist.
bool setVehicleControlInput(Entity vehicle, std::uint32_t key, float value);
bool setVehicleControlOverride(Entity vehicle, bool on);

float vehicleControl(Entity vehicle, std::uint32_t key);
float vehicleThrottle(Entity vehicle);
float vehicleBrake(Entity vehicle);
float vehicleHandbrake(Entity vehicle);
float vehicleSteering(Entity vehicle);
float wheelTraction(Entity vehicle);

// The car's own chassis record through ViceHook's per-instance handling
// exports (0.22+; the chassis fields, this one included, since 0.29.2).
// Reading gives the value the car's model ships with, writing replaces it for
// this car alone, so an assist can use the real handling number instead of a
// scripted substitute. Both return false when the export or the field is
// missing, and nothing is written then. Script thread only.
inline constexpr std::uint32_t kHandlingLowSpeedTractionLoss = 0x320358FFu;
inline constexpr std::uint32_t kHandlingBrakeForce = 0x16AA4AD2u;
inline constexpr std::uint32_t kHandlingBrakeBias = 0xDE308644u;
bool readVehicleHandlingField(Entity vehicle, std::uint32_t field, float& out);
bool writeVehicleHandlingField(Entity vehicle, std::uint32_t field,
                               float value);

// The wheels through ViceHook's vehicleWheels (0.29.2+): radius, rotation
// speed and whether the engine drives that wheel. Returns how many were
// written, or 0 when the export is missing or the car's wheels cannot be read,
// so the caller falls back to the rpm/speed signal instead of a zero.
int readVehicleWheels(Entity vehicle, WheelSample* out, int cap);

// Whether the loader exposes the handling get/set pair, which is what decides
// if a strength above the grip limit is delivered by bleeding speed or by the
// car's own brake force.
bool handlingFieldsAvailable();

// ViceHook's game state bits (VH_STATE_*, 0.32+), or 0 when the loader has no
// gameState export: the caller then behaves as if the player were driving.
std::uint32_t gameStateNow();

// The entity's velocity, as a vector.
Vector3 speedVector(Entity vehicle);

}  // namespace drivingoverhaul
