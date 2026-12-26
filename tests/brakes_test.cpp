#include "brakes.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static bool near(float a, float b) {
    return std::fabs(a - b) < 1e-4f;
}

int main() {
    using drivingoverhaul::BrakeAssistOutput;
    using drivingoverhaul::computeBrakeAssist;

    // No pedal, or crawling: never touch anything.
    auto idle = computeBrakeAssist(0.0f, 0.0f, 20.0f, 2.0f, 0.0f, 0.016f);
    CHECK(!idle.active);
    CHECK(idle.speedScale == 1.0f);

    auto slow = computeBrakeAssist(1.0f, 0.0f, 1.0f, 2.0f, 0.0f, 0.016f);
    CHECK(!slow.active);

    // Stock settings do nothing at all.
    auto stock = computeBrakeAssist(1.0f, 0.0f, 20.0f, 1.0f, 0.0f, 0.016f);
    CHECK(!stock.active);

    // Strength alone: doubled pedal request and extra deceleration.
    auto strong = computeBrakeAssist(1.0f, 0.0f, 20.0f, 2.0f, 0.0f, 0.016f);
    CHECK(strong.active);
    CHECK(near(strong.brakeAmount, 2.0f));
    CHECK(strong.speedScale < 0.999f && strong.speedScale >= 0.72f);

    // Strength is clamped and the native amount never exceeds 3.
    auto mad = computeBrakeAssist(1.0f, 0.0f, 20.0f, 3.0f, 1.0f, 0.016f);
    CHECK(mad.active);
    CHECK(mad.brakeAmount <= 3.0f);
    CHECK(mad.brakeAmount > 3.0f * 0.9f);

    // Front bias adds stopping authority.
    auto front = computeBrakeAssist(0.5f, 0.0f, 20.0f, 2.0f, 0.5f, 0.016f);
    CHECK(near(front.brakeAmount, 0.5f * 2.0f * 1.075f));

    // Rear bias asks for the handbrake pulse only when hard and fast enough.
    auto rearFast = computeBrakeAssist(0.6f, 0.0f, 10.0f, 1.0f, -0.5f, 0.016f);
    CHECK(rearFast.active);
    CHECK(rearFast.pulseHandbrake);
    auto rearSlow = computeBrakeAssist(0.6f, 0.0f, 5.0f, 1.0f, -0.5f, 0.016f);
    CHECK(rearSlow.active);
    CHECK(!rearSlow.pulseHandbrake);
    auto rearGentle =
        computeBrakeAssist(0.2f, 0.0f, 10.0f, 1.0f, -0.5f, 0.016f);
    CHECK(!rearGentle.pulseHandbrake);

    // The 1.0.2.1 brake trigger can arrive as negative throttle.
    auto negThrottle =
        computeBrakeAssist(0.0f, -0.8f, 20.0f, 2.0f, 0.0f, 0.016f);
    CHECK(negThrottle.active);
    CHECK(near(negThrottle.brakeAmount, 1.6f));

    // Garbage in, stock out.
    auto nanAll = computeBrakeAssist(NAN, NAN, NAN, NAN, NAN, NAN);
    CHECK(!nanAll.active);
    CHECK(nanAll.speedScale == 1.0f);

    // dt of 0 must not divide by zero or scale velocity.
    auto stoppedClock = computeBrakeAssist(1.0f, 0.0f, 20.0f, 2.0f, 0.0f, 0.0f);
    CHECK(stoppedClock.active);
    CHECK(stoppedClock.speedScale == 1.0f);

    return failures == 0 ? 0 : 1;
}
