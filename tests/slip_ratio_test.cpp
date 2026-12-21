#include "slip_ratio.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static drivingoverhaul::SlipRatioInput sample(int gear, float rpm,
                                              float kph, float throttle) {
    drivingoverhaul::SlipRatioInput in;
    in.gear = gear;
    in.firstGear = 1;
    in.rpmShare = rpm;
    in.speedKph = kph;
    in.throttle = throttle;
    return in;
}

int main() {
    using drivingoverhaul::SlipRatioState;
    using drivingoverhaul::updateSlipRatio;

    // Nothing is detected until the grip ratio for that gear is known.
    CHECK(!updateSlipRatio(SlipRatioState{},
                           sample(4, 0.55f, 100.0f, 1.0f)));

    // Part-throttle samples teach the grip ratio; full throttle is then
    // compared against it. 0.55 at 100 kph is the reference, so 0.65 is 18%
    // higher and 0.56 only 1.8%.
    {
        SlipRatioState state;
        for (int i = 0; i < 3; ++i)
            CHECK(!updateSlipRatio(state, sample(4, 0.55f, 100.0f, 0.4f)));
        CHECK(!updateSlipRatio(state, sample(4, 0.56f, 100.0f, 1.0f)));
        CHECK(updateSlipRatio(state, sample(4, 0.65f, 100.0f, 1.0f)));
    }

    // Grip is learned per gear: fourth tells you nothing about second.
    {
        SlipRatioState state;
        for (int i = 0; i < 3; ++i)
            updateSlipRatio(state, sample(4, 0.55f, 100.0f, 0.4f));
        CHECK(!updateSlipRatio(state, sample(2, 0.65f, 30.0f, 1.0f)));
    }

    // Reverse and neutral are not geared: never learn, never detect.
    {
        SlipRatioState state;
        for (int i = 0; i < 5; ++i)
            CHECK(!updateSlipRatio(state, sample(0, 0.90f, 10.0f, 0.4f)));
    }

    // Too slow to trust the ratio (clutch slip, gear changes).
    {
        SlipRatioState state;
        for (int i = 0; i < 3; ++i)
            updateSlipRatio(state, sample(4, 0.20f, 15.0f, 0.4f));
        CHECK(!updateSlipRatio(state, sample(4, 0.60f, 15.0f, 1.0f)));
    }

    // Full throttle never teaches the baseline: that is exactly when the tyres
    // light up, so a spinning sample must not become the reference.
    {
        SlipRatioState state;
        for (int i = 0; i < 5; ++i)
            CHECK(!updateSlipRatio(state, sample(4, 0.80f, 100.0f, 1.0f)));
    }

    // The trigger is a parameter so a loose car can be tuned without touching
    // the detector: 9% over the reference is inside a 25% window, outside a 5%.
    {
        SlipRatioState state;
        for (int i = 0; i < 3; ++i)
            updateSlipRatio(state, sample(4, 0.55f, 100.0f, 0.4f));
        CHECK(updateSlipRatio(state, sample(4, 0.60f, 100.0f, 1.0f), 0.05f));
        CHECK(!updateSlipRatio(state, sample(4, 0.60f, 100.0f, 1.0f), 0.25f));
    }

    // Coasting off the throttle reports nothing, however odd the ratio looks.
    {
        SlipRatioState state;
        for (int i = 0; i < 3; ++i)
            updateSlipRatio(state, sample(4, 0.55f, 100.0f, 0.4f));
        CHECK(!updateSlipRatio(state, sample(4, 0.90f, 100.0f, 0.0f)));
    }

    return failures == 0 ? 0 : 1;
}
