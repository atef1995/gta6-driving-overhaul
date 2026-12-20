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
    {"RB", 0x0200},
    {"LB", 0x0100},
    {"RS", 0x0080},
    {"LS", 0x0040},
    {"Y", 0x8000},
    {"B", 0x2000},
    {"X", 0x4000},
    {"A", 0x1000},
    {"D-pad right", 0x0008},
    {"D-pad down", 0x0002},
    {"D-pad up", 0x0001},
    {"D-pad left", 0x0004},
    {"Off", 0x0000},
};

// Defaults, by name so a table edit cannot silently move them.
inline constexpr int kPadButtonDefaultMode = 0;   // RB
inline constexpr int kPadButtonDefaultTc = 9;     // D-pad down
inline constexpr int kPadButtonDefaultSc = 8;     // D-pad right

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

}  // namespace drivingoverhaul
