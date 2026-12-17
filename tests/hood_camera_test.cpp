#include "hood_camera.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

int main() {
    CHECK(drivingoverhaul::joaat("WEAPON_PISTOL") == 0x1B06D571u);
    CHECK(drivingoverhaul::joaat("DEFAULT_SCRIPTED_CAMERA") == 0x019286A9u);
    CHECK(drivingoverhaul::joaat("DEFAULT_SCRIPTED_FLY_CAMERA") == 0xFFE1773Du);

    const auto setup = drivingoverhaul::hoodCamSetup();
    CHECK(setup.offset.x == 0.0f);
    CHECK(setup.offset.y > 1.0f);
    CHECK(setup.offset.z > 0.8f);
    CHECK(setup.fov == 60.0f);

    return failures == 0 ? 0 : 1;
}
