#pragma once

#include <cstdint>

#include "types.h"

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

// The entity's velocity, as a vector.
Vector3 speedVector(Entity vehicle);

}  // namespace drivingoverhaul
