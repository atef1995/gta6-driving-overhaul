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

    // The pedal is reported raw so the caller can drive the native brake input
    // with it while the extra force lives in the car's own record.
    auto pedalOut = computeBrakeAssist(0.6f, 0.0f, 20.0f, 2.0f, 0.0f, 0.016f);
    CHECK(pedalOut.active);
    CHECK(near(pedalOut.pedal, 0.6f));
    CHECK(pedalOut.brakeAmount > pedalOut.pedal);  // the fallback still scales

    // The handling fields: force is the stock value times the strength, and
    // nothing is written at stock strength or stock bias.
    using drivingoverhaul::brakeHandling;
    auto stockFields = brakeHandling(0.45f, 0.58f, 1.0f, 0.0f);
    CHECK(!stockFields.active());

    auto stronger = brakeHandling(0.45f, 0.58f, 1.5f, 0.0f);
    CHECK(stronger.active());
    CHECK(stronger.writeForce);
    CHECK(near(stronger.brakeForce, 0.675f));
    CHECK(!stronger.writeBias);

    // A strength below stock weakens the brakes, which is a real setting too.
    auto weaker = brakeHandling(0.45f, 0.58f, 0.5f, 0.0f);
    CHECK(weaker.writeForce);
    CHECK(near(weaker.brakeForce, 0.225f));

    // Bias moves the split off the car's own value, one way or the other.
    auto frontFields = brakeHandling(0.45f, 0.58f, 1.0f, 0.5f);
    CHECK(frontFields.writeBias);
    CHECK(!frontFields.writeForce);
    CHECK(near(frontFields.bias, 0.73f));
    auto rear = brakeHandling(0.45f, 0.58f, 1.0f, -0.5f);
    CHECK(near(rear.bias, 0.43f));

    // A tiny bias is not a setting change: it must not churn the record.
    CHECK(!brakeHandling(0.45f, 0.58f, 1.0f, 0.01f).writeBias);

    // Values the loader would refuse are clamped instead of written raw, and a
    // missing stock value writes nothing at all.
    auto clamped = brakeHandling(0.45f, 0.58f, 30.0f, 5.0f);
    CHECK(clamped.brakeForce <= 9.99f);
    CHECK(clamped.bias <= 0.95f);
    auto unknown = brakeHandling(0.0f, -1.0f, 1.5f, 0.5f);
    CHECK(!unknown.active());

    // A strength above the grip limit is not written to the car: the field stops
    // at 1.50 and the rest is bled from the speed, which is how the same number
    // behaved before the field existed.
    auto beyondLimit = brakeHandling(0.45f, 0.58f, 3.0f, 0.0f);
    CHECK(beyondLimit.writeForce);
    CHECK(near(beyondLimit.brakeForce, 0.675f));  // 0.45 * 1.50, not * 3

    // With the field carrying the strength, nothing is bled up to the limit and
    // the old bleed returns above it.
    using drivingoverhaul::computeBrakeAssist;
    auto fieldAtLimit =
        computeBrakeAssist(1.0f, 0.0f, 20.0f, 1.5f, 0.0f, 0.016f, true);
    CHECK(fieldAtLimit.active);
    CHECK(fieldAtLimit.speedScale == 1.0f);
    auto fieldAbove =
        computeBrakeAssist(1.0f, 0.0f, 20.0f, 3.0f, 0.0f, 0.016f, true);
    CHECK(fieldAbove.speedScale < 0.999f);
    // ... and a loader without the fields keeps the old threshold of 1.0.
    auto noFieldAtLimit =
        computeBrakeAssist(1.0f, 0.0f, 20.0f, 1.5f, 0.0f, 0.016f, false);
    CHECK(noFieldAtLimit.speedScale < 0.999f);

    // Brake boost off: the car's own brakes only, whatever the strength. This is
    // the "authentic" choice, and it must never bleed speed.
    auto authentic =
        computeBrakeAssist(1.0f, 0.0f, 20.0f, 3.0f, 0.0f, 0.016f, true, false);
    CHECK(authentic.active);
    CHECK(authentic.speedScale == 1.0f);
    auto authenticNoField =
        computeBrakeAssist(1.0f, 0.0f, 20.0f, 3.0f, 0.0f, 0.016f, false, false);
    CHECK(authenticNoField.speedScale == 1.0f);

    return failures == 0 ? 0 : 1;
}
