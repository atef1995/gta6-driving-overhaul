#pragma once

#include <cstdint>

#include "types.h"

namespace drivingoverhaul {
struct AssistOutput;
}

// Where the CSV lives, set once from the plugin INI path.
void setTelemetryPath(const char* path);

// The optional driving CSV: one row every 100 ms while the player is seated, for
// tuning the assists against a saved drive.
void openTelemetry();
void closeTelemetry();
void writeTelemetry(Entity vehicle, float speed, float slip,
                    const drivingoverhaul::AssistOutput& assist,
                    std::uint32_t model, int gear, int firstGear, int tc,
                    int sc, bool wheelspin);
