#include "fps_cost.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static bool close(float a, float b, float tolerance) {
    const float diff = a > b ? a - b : b - a;
    return diff <= tolerance;
}

int main() {
    using namespace drivingoverhaul;

    // A 60 frames a second frame is 16.67 thousandths of a second.
    CHECK(close(fpsFromFrameMs(1000.0f / 60.0f), 60.0f, 0.01f));
    CHECK(close(fpsFromFrameMs(1000.0f / 30.0f), 30.0f, 0.01f));
    CHECK(fpsFromFrameMs(0.0f) == 0.0f);
    CHECK(fpsFromFrameMs(-5.0f) == 0.0f);

    // A tenth of a millisecond at 60 fps costs about 0.036 fps: real, tiny.
    CHECK(close(fpsLostTo(1000.0f / 60.0f, 0.1f), 0.3559f, 0.01f));
    // At 30 fps the same cost removes about a tenth of a frame per second.
    CHECK(close(fpsLostTo(1000.0f / 30.0f, 0.1f), 0.09f, 0.01f));
    // Half the frame would double the frame rate without us.
    CHECK(close(fpsLostTo(1000.0f / 30.0f, 1000.0f / 60.0f), 30.0f, 0.1f));

    // Nonsense in the numbers gives zero, never a divide by nothing.
    CHECK(fpsLostTo(0.0f, 1.0f) == 0.0f);
    CHECK(fpsLostTo(16.0f, 0.0f) == 0.0f);
    CHECK(fpsLostTo(16.0f, -1.0f) == 0.0f);
    CHECK(fpsLostTo(16.0f, 16.0f) == 0.0f);
    CHECK(fpsLostTo(16.0f, 20.0f) == 0.0f);

    return failures == 0 ? 0 : 1;
}