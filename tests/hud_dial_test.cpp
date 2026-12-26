#include "hud_dial.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static bool near(float a, float b, float tol = 0.003f) {
    return std::fabs(a - b) <= tol;
}

static float degOf(float kmh) {
    return drivingoverhaul::dialNeedleAngle(kmh) * 180.0f / 3.1415926535f + 90.0f;
}

int main() {
    using namespace drivingoverhaul;

    // Every printed number lands exactly on its measured angle. This is the test
    // that matters: a needle pointing at the wrong label is the whole bug.
    for (std::size_t i = 0; i < kDialPointCount; ++i) {
        const DialPoint& point = kDialPoints[i];
        float expected = point.degFromTwelve;
        // Angles past twelve o'clock come back unwrapped (360-439 degrees).
        if (i >= 7)
            expected += 360.0f;
        CHECK(near(degOf(point.kmh), expected, 0.01f));
    }

    // Between two printed numbers the needle is halfway, which is how the dial
    // reads: 100 km/h is not printed but sits between 80 and 120.
    CHECK(near(degOf(100.0f), (307.4f + 328.6f) * 0.5f, 0.01f));
    CHECK(near(degOf(200.0f), 33.3f + 360.0f + (58.8f - 33.3f) * 0.5f, 0.01f));

    // Standing still and past full scale both clamp to the ends.
    CHECK(near(degOf(0.0f), 227.4f, 0.01f));
    CHECK(near(degOf(-40.0f), 227.4f, 0.01f));
    CHECK(near(degOf(900.0f), 129.2f + 360.0f, 0.01f));
    CHECK(near(degOf(std::nanf("")), 227.4f, 0.01f));

    // The needle only ever sweeps clockwise as speed rises.
    float previous = degOf(0.0f);
    for (float kmh = 5.0f; kmh <= 300.0f; kmh += 5.0f) {
        const float angle = degOf(kmh);
        CHECK(angle >= previous);
        previous = angle;
    }

    return failures == 0 ? 0 : 1;
}
