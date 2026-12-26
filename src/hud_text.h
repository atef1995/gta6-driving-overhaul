#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "assists.h"

namespace drivingoverhaul {

// Drive-mode selectors as they are persisted in the INI and held in the plugin's
// atomics. Kept here so the HUD text helpers take a named value instead of the
// bare ints the atomics carry.
enum class DriveMode { Normal = 0, Sport = 1, Manual = 2 };

inline DriveMode driveModeFromInt(int value) {
    switch (value) {
    case 1:
        return DriveMode::Sport;
    case 2:
        return DriveMode::Manual;
    default:
        return DriveMode::Normal;
    }
}

// Two ways the HUD spells the gear, so eight styles keep one implementation:
//  - FloorNumber: "3" for third, "R" in reverse — the bar and gauge panels.
//  - DriveMode:   "D"/"S"/"M3" (and "MR" in reverse) — the picture dials, whose
//                 artwork has an LCD instead of a shift lever.
enum class GearFormat { FloorNumber, DriveMode };

// Writes the gear text and returns true when the gearbox is known. `engaged` and
// `first` are raw gearbox indices: a gear below the first forward gear is
// reverse, which is why the two formats spell it differently.
inline bool gearLabel(int driveModeValue, int engaged, int first,
                      bool gearKnown, GearFormat format, char* out,
                      std::size_t size) {
    if (out == nullptr || size == 0)
        return false;
    out[0] = '\0';
    if (!gearKnown)
        std::snprintf(out, size, "--");
    else if (format == GearFormat::FloorNumber)
        std::snprintf(out, size, engaged < first ? "R" : "%d",
                      engaged - first + 1);
    else if (driveModeFromInt(driveModeValue) == DriveMode::Manual)
        std::snprintf(out, size, engaged < first ? "MR" : "M%d",
                      engaged - first + 1);
    else if (driveModeFromInt(driveModeValue) == DriveMode::Sport)
        std::snprintf(out, size, "S");
    else
        std::snprintf(out, size, "D");
    return gearKnown;
}

// A chip's accent and short label carry the mode, so the panel and the picture
// styles spell the same state the same way.
inline std::uint32_t assistColour(int modeValue) {
    switch (modeValue) {
    case 1:
        return 0x32D74BFF;
    case 2:
        return 0xFF8C00FF;
    case 3:
        return 0xFF453AFF;
    default:
        return 0x7A8494FF;
    }
}

inline const char* assistShortName(int modeValue) {
    switch (modeValue) {
    case 1:
        return "N";
    case 2:
        return "S";
    case 3:
        return "OFF";
    default:
        return "D";
    }
}

// A picture HUD's TC/SC tag: the name while that assist is cutting (blinking),
// a standing "<name> OFF" when the player switched it off, and nothing at all
// while the assist is enabled but not intervening. An invisible tag keeps the frame uncluttered,
// which is what every picture style does.
struct AssistTag {
    bool visible;
    bool off;
};

inline AssistTag assistTag(AssistMode mode, bool cutting) {
    if (mode == AssistMode::Off)
        return AssistTag{true, true};
    if (assistLamp(mode, cutting) == AssistLamp::Active)
        return AssistTag{true, false};
    return AssistTag{false, false};
}

// Lamp colours, shared so the four picture styles cannot drift: amber while the
// assist cuts, a dim amber for the blink's off half, and red for the standing
// OFF state. The AMG2 screen is larger and uses a brighter red, hence the
// parameter rather than a second bright constant in the draw code.
inline constexpr std::uint32_t kLampOnColour = 0xFFC24BFF;
inline constexpr std::uint32_t kLampDimColour = 0x7A5620FF;
inline constexpr std::uint32_t kLampOffColour = 0x9A4A4AFF;
inline constexpr std::uint32_t kLampOffColourBright = 0xD0534AFF;

inline std::uint32_t assistTagColour(const AssistTag& tag, bool flashOn,
                                     std::uint32_t offColour = kLampOffColour) {
    if (!tag.visible)
        return 0;
    if (tag.off)
        return offColour;
    return flashOn ? kLampOnColour : kLampDimColour;
}

}  // namespace drivingoverhaul
