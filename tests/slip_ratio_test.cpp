#include "slip_ratio.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static drivingoverhaul::SlipRatioInput sample(int gear, float rpm, float kph,
                                              float throttle,
                                              unsigned long long nowMs) {
    drivingoverhaul::SlipRatioInput in;
    in.gear = gear;
    in.firstGear = 1;
    in.rpmShare = rpm;
    in.speedKph = kph;
    in.throttle = throttle;
    in.nowMs = nowMs;
    return in;
}

int main() {
    using drivingoverhaul::SlipRatioState;
    using drivingoverhaul::updateSlipRatio;

    // Nothing is reported before the first window has elapsed.
    {
        SlipRatioState state;
        CHECK(!updateSlipRatio(state, sample(4, 0.60f, 100.0f, 1.0f, 0))
                   .spinning);
        CHECK(!updateSlipRatio(state, sample(4, 0.75f, 102.0f, 1.0f, 200))
                   .spinning);
    }

    // Grip: engine and road speed rise by the same fraction over the window, so
    // there is no slip to report however high the load is.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(4, 0.60f, 100.0f, 1.0f, 0));
        CHECK(!updateSlipRatio(state, sample(4, 0.66f, 110.0f, 1.0f, 400))
                   .spinning);
    }

    // Spin: rpm climbs 25% while the road speed barely moves.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(2, 0.60f, 100.0f, 1.0f, 0));
        const auto spin =
            updateSlipRatio(state, sample(2, 0.75f, 102.0f, 1.0f, 400));
        CHECK(spin.spinning);
        CHECK(spin.severity > 0.50f && spin.severity < 1.0f);
    }

    // A car sitting on the limiter in top gear is not spinning: rpm is flat
    // while the road speed still creeps up. This is the case an absolute ratio
    // reference got wrong.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(8, 0.99f, 260.0f, 1.0f, 0));
        CHECK(!updateSlipRatio(state, sample(8, 0.99f, 261.0f, 1.0f, 400))
                   .spinning);
    }

    // rpm falling while the speed rises is engine braking, never spin.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(4, 0.90f, 100.0f, 0.1f, 0));
        CHECK(!updateSlipRatio(state, sample(4, 0.70f, 104.0f, 0.1f, 400))
                   .spinning);
    }

    // The verdict holds between windows: the next window has not elapsed yet,
    // but a spin the last one saw must keep reporting, or the cut and the lamp
    // pulse once per window instead of staying on.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(2, 0.60f, 100.0f, 1.0f, 0));
        CHECK(updateSlipRatio(state, sample(2, 0.75f, 102.0f, 1.0f, 400))
                  .spinning);
        CHECK(updateSlipRatio(state, sample(2, 0.78f, 103.0f, 1.0f, 500))
                  .spinning);
        CHECK(!updateSlipRatio(state, sample(2, 0.80f, 112.0f, 1.0f, 800))
                   .spinning);
    }

    // The window rolls: a lasting spin is reported again on the next window, and
    // a clean window afterwards clears it.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(2, 0.60f, 100.0f, 1.0f, 0));
        CHECK(updateSlipRatio(state, sample(2, 0.75f, 102.0f, 1.0f, 400))
                  .spinning);
        CHECK(updateSlipRatio(state, sample(2, 0.90f, 104.0f, 1.0f, 800))
                  .spinning);
        CHECK(!updateSlipRatio(state, sample(2, 0.96f, 114.0f, 1.0f, 1200))
                   .spinning);
    }

    // A gear change throws the window away: the ratio steps for honest reasons.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(4, 0.60f, 100.0f, 1.0f, 0));
        // The first frame in the new gear re-anchors instead of comparing.
        // 0.60 at 100 kph in fourth would be 0.45 at 100 kph in fifth only if the
        // comparison survived the shift, and it must not.
        CHECK(!updateSlipRatio(state, sample(5, 0.45f, 100.0f, 1.0f, 400))
                   .spinning);
        CHECK(state.lastGear == 5);
        // From there the window is honest again: 0.45 -> 0.48 rpm (+6.7%) while
        // 100 -> 106 kph (+6.0%) is grip, not spin.
        CHECK(!updateSlipRatio(state, sample(5, 0.48f, 106.0f, 1.0f, 800))
                   .spinning);
    }

    // Off throttle there is nothing to cut, however odd the numbers look.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(4, 0.60f, 100.0f, 0.0f, 0));
        CHECK(!updateSlipRatio(state, sample(4, 0.90f, 100.0f, 0.0f, 400))
                   .spinning);
    }

    // Too slow to arm: clutch slip and gear changes dominate down there.
    {
        SlipRatioState state;
        for (int i = 0; i < 6; ++i)
            CHECK(!updateSlipRatio(state,
                                   sample(1, 0.50f, 15.0f, 1.0f, i * 400ULL))
                       .spinning);
        CHECK(!state.armed);
    }

    // Reverse and neutral are not geared.
    {
        SlipRatioState state;
        for (int i = 0; i < 6; ++i)
            CHECK(!updateSlipRatio(state,
                                   sample(0, 0.90f, 10.0f, 1.0f, i * 400ULL))
                       .spinning);
        CHECK(!state.armed);
    }

    // The severity saturates: a big rate of change is a full-strength cut.
    {
        SlipRatioState state;
        updateSlipRatio(state, sample(1, 0.40f, 40.0f, 1.0f, 0));
        const auto spin =
            updateSlipRatio(state, sample(1, 0.80f, 40.0f, 1.0f, 400));
        CHECK(spin.spinning);
        CHECK(spin.severity >= 0.99f);
    }

    return failures == 0 ? 0 : 1;
}
