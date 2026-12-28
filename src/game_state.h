#pragma once

#include <cstdint>

namespace drivingoverhaul {

// ViceHook's gameState bits, spelled out here so this header stays pure (no
// natives, no SDK); src/plugin.cpp static_asserts them against VH_STATE_* at the
// call site, so a change in the SDK breaks the build instead of the overlay.
inline constexpr std::uint32_t kGameLoading = 1u;
inline constexpr std::uint32_t kGameFadedOut = 2u;
inline constexpr std::uint32_t kGameFading = 4u;
inline constexpr std::uint32_t kGameMap = 8u;
inline constexpr std::uint32_t kGamePauseMenu = 16u;
inline constexpr std::uint32_t kGamePaused = 32u;
inline constexpr std::uint32_t kGameSwitching = 64u;
inline constexpr std::uint32_t kGameCutscene = 128u;
inline constexpr std::uint32_t kGameDead = 256u;
inline constexpr std::uint32_t kGameShopMenu = 512u;
inline constexpr std::uint32_t kGamePhone = 1024u;

// The player is not driving: the overlay has no business on screen and the
// assists have no business writing to the car. The pause menu is in here even
// though ViceHook stops the script fiber while it is up — the overlay is then
// simply not redrawn, and if a build does keep running us we still stay quiet.
inline constexpr std::uint32_t kGameHideHud =
    kGameLoading | kGameFadedOut | kGameFading | kGameMap | kGamePauseMenu |
    kGamePaused | kGameSwitching | kGameCutscene | kGameDead | kGameShopMenu |
    kGamePhone;

inline bool hudHidden(std::uint32_t state) {
    return (state & kGameHideHud) != 0;
}

// Same set: an assist that keeps cutting power during a cutscene is at best
// invisible and at worst leaves the car's handling fields tuned afterwards.
inline bool assistsSuppressed(std::uint32_t state) {
    return hudHidden(state);
}

// The first set bit, for the log line that says why the overlay went quiet.
// Empty when nothing in the mask is on.
inline const char* gameStateName(std::uint32_t state) {
    if ((state & kGameCutscene) != 0)
        return "cutscene";
    if ((state & kGameMap) != 0)
        return "map";
    if ((state & kGamePhone) != 0)
        return "phone";
    if ((state & kGameShopMenu) != 0)
        return "shop menu";
    if ((state & kGameSwitching) != 0)
        return "switching";
    if ((state & kGameDead) != 0)
        return "dead";
    if ((state & kGamePauseMenu) != 0)
        return "pause menu";
    if ((state & kGamePaused) != 0)
        return "paused";
    if ((state & kGameFading) != 0)
        return "fading";
    if ((state & kGameFadedOut) != 0)
        return "faded out";
    if ((state & kGameLoading) != 0)
        return "loading";
    return "";
}

}  // namespace drivingoverhaul
