#pragma once

#include <cstdint>

namespace drivingoverhaul {

// XInput button bits, the same layout ViceHook's VhPad.buttons uses
// (main.h: "Same layout as XINPUT_GAMEPAD: A is cross, B circle").
struct PadButtonBinding {
    const char* name;
    std::uint16_t mask;
};

inline constexpr PadButtonBinding kPadButtons[] = {
    {"RB", 0x0200},         {"LB", 0x0100},       {"RS", 0x0080},
    {"LS", 0x0040},         {"Y", 0x8000},        {"B", 0x2000},
    {"X", 0x4000},          {"A", 0x1000},        {"D-pad right", 0x0008},
    {"D-pad down", 0x0002}, {"D-pad up", 0x0001}, {"D-pad left", 0x0004},
    {"Off", 0x0000},
};

// Defaults, by name so a table edit cannot silently move them.
// B and X shift gears in Manual mode. The bumpers and the D-pad stay with the
// driving settings they already had: RB cycles the drive mode, D-pad
// down/right the assists.
inline constexpr int kPadButtonDefaultMode = 0;       // RB
inline constexpr int kPadButtonDefaultTc = 9;         // D-pad down
inline constexpr int kPadButtonDefaultSc = 8;         // D-pad right
inline constexpr int kPadButtonDefaultShiftUp = 5;    // B
inline constexpr int kPadButtonDefaultShiftDown = 6;  // X

// Menu control on the pad, using only the buttons ViceHook can keep from the
// game (PAD_NAV covers the d-pad, A and B). The bumpers and the sticks are NOT
// blockable: on foot RB fires the weapon, so any menu action on a bumper is a
// shot fired every time. B is therefore the menu modifier.
//   B + A          open / close the menu
//   A              activate the selected row (Enter)
//   d-pad          up/down select, left/right change a value
//   B + left/right previous / next tab
inline constexpr int kPadButtonMenuModifier = 5;  // B: menu modifier
inline constexpr int kPadButtonMenuButton = 7;    // A: Enter, B+A open/close
inline constexpr int kPadButtonMenuUp = 10;       // D-pad up
inline constexpr int kPadButtonMenuDown = 9;      // D-pad down
inline constexpr int kPadButtonMenuLeft = 11;     // D-pad left
inline constexpr int kPadButtonMenuRight = 8;     // D-pad right

// Hold to look back from the hood camera. RS is the right stick click: it is not
// one of the buttons ViceHook lets a plugin take from the game (only PAD_NAV is
// blockable), so it is read, not blocked - and it needs no menu modifier because
// it only acts while our own script camera is rendering, when the game's own
// look-back is not on screen anyway.
inline constexpr int kPadButtonHoodLookBack = 2;  // RS

// Look-back needs the hood camera live first; otherwise RS belongs to the game.
inline bool padLookBackAllowed(bool seatedInVehicle, bool menuOpen,
                               bool hoodCamActive) {
    return seatedInVehicle && !menuOpen && hoodCamActive;
}

// What the pad is allowed to do, decided once per frame and shared by the two
// pad handlers in plugin.cpp. On foot the mod listens to exactly one gesture:
// the menu open/close combo. Everything else is dropped, so a d-pad press while
// walking cannot nudge a setting (drive mode, traction control) that then saves
// itself to the INI.
inline bool padDrivingActionsAllowed(bool seatedInVehicle, bool menuOpen,
                                     bool launchActive) {
    return seatedInVehicle && !menuOpen && !launchActive;
}

// Menu navigation and edits (d-pad, A, B + d-pad) need a car. On foot the menu
// may be opened and closed and nothing else.
inline bool padMenuEditAllowed(bool seatedInVehicle) {
    return seatedInVehicle;
}

inline constexpr int kPadButtonCount =
    static_cast<int>(sizeof(kPadButtons) / sizeof(kPadButtons[0]));

inline int padButtonIndexFromInt(int value) {
    if (value < 0)
        return 0;
    if (value >= kPadButtonCount)
        return kPadButtonCount - 1;
    return value;
}

inline const char* padButtonName(int index) {
    return kPadButtons[padButtonIndexFromInt(index)].name;
}

inline bool padButtonDown(std::uint16_t buttons, int index) {
    const std::uint16_t mask = kPadButtons[padButtonIndexFromInt(index)].mask;
    return mask != 0 && (buttons & mask) != 0;
}

inline std::uint16_t padButtonMask(int index) {
    return kPadButtons[padButtonIndexFromInt(index)].mask;
}

// Two actions on one button fire together, which reads in game as a double
// action (RB both shifting up and cycling the drive mode). Bindings are
// resolved in array order: the earlier entry keeps its button, a duplicate
// steps forward through the table to the first free one, and is turned off
// only when every other button is taken. Returns how many entries moved.
inline int resolvePadButtonConflicts(int* bindings, int count) {
    int moved = 0;
    for (int i = 0; i < count; ++i) {
        if (padButtonMask(bindings[i]) == 0)
            continue;  // Off never conflicts
        bool duplicate = false;
        for (int j = 0; j < i; ++j) {
            if (padButtonMask(bindings[j]) == padButtonMask(bindings[i])) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            continue;

        bool found = false;
        for (int step = 1; step < kPadButtonCount && !found; ++step) {
            const int candidate =
                (padButtonIndexFromInt(bindings[i]) + step) % kPadButtonCount;
            if (padButtonMask(candidate) == 0)
                continue;
            bool taken = false;
            for (int j = 0; j < i; ++j) {
                if (padButtonMask(bindings[j]) == padButtonMask(candidate)) {
                    taken = true;
                    break;
                }
            }
            if (!taken) {
                bindings[i] = candidate;
                found = true;
            }
        }
        if (!found)
            bindings[i] = kPadButtonCount - 1;  // Off
        ++moved;
    }
    return moved;
}

}  // namespace drivingoverhaul
