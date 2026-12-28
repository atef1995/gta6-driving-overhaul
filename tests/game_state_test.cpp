#include "game_state.h"

#include <cstdio>
#include <string>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

int main() {
    using namespace drivingoverhaul;

    // Driving normally: the overlay and the assists are live.
    CHECK(!hudHidden(0));
    CHECK(!assistsSuppressed(0));
    CHECK(gameStateName(0)[0] == '\0');

    // Every state that means "not driving" hides the overlay.
    CHECK(hudHidden(kGameCutscene));
    CHECK(hudHidden(kGameMap));
    CHECK(hudHidden(kGamePhone));
    CHECK(hudHidden(kGameShopMenu));
    CHECK(hudHidden(kGameSwitching));
    CHECK(hudHidden(kGameDead));
    CHECK(hudHidden(kGamePauseMenu));
    CHECK(hudHidden(kGamePaused));
    CHECK(hudHidden(kGameLoading));
    CHECK(hudHidden(kGameFadedOut));
    CHECK(hudHidden(kGameFading));

    // The assists follow the same set, so a cutscene cannot leave a car tuned.
    CHECK(assistsSuppressed(kGameCutscene));
    CHECK(assistsSuppressed(kGameMap));

    // Combined bits: one that hides is enough.
    CHECK(hudHidden(kGameMap | kGamePhone));
    CHECK(!hudHidden(kGameMap & 0u));

    // The name follows the most specific state first, so a log line during a
    // cutscene says cutscene even if the map bit is also set.
    CHECK(std::string(gameStateName(kGameCutscene | kGameMap)) == "cutscene");
    CHECK(std::string(gameStateName(kGameMap)) == "map");
    CHECK(std::string(gameStateName(kGameLoading)) == "loading");

    return failures == 0 ? 0 : 1;
}
