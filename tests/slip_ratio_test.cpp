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

// Feed `count` samples of the same values, returning the last result.
static drivingoverhaul::SlipResult feed(drivingoverhaul::SlipRatioState& state,
                                        int count,
                                        const drivingoverhaul::SlipRatioInput& in) {
    drivingoverhaul::SlipResult last;
    for (int i = 0; i < count; ++i)
        last = drivingoverhaul::updateSlipRatio(state, in);
    return last;
}

int main() {
    using drivingoverhaul::SlipRatioState;
    using drivingoverhaul::updateSlipRatio;

    // Nothing is reported until the grip ratio for that gear is known: the gear
    // has to sit still for a few frames and five part-throttle samples have to
    // land in the history.
    CHECK(!updateSlipRatio(SlipRatioState{}, sample(4, 0.55f, 100.0f, 1.0f))
               .spinning);
    {
        SlipRatioState state;
        CHECK(!feed(state, 6, sample(4, 0.55f, 100.0f, 0.4f)).spinning);
        // Six samples is enough history, but the first three only arm the
        // stability counter, so this one still has nothing to compare against.
        CHECK(!updateSlipRatio(state, sample(4, 0.80f, 100.0f, 1.0f)).spinning);
    }

    // Part throttle teaches the grip ratio; a full-throttle sample 18% above it
    // is spinning, one 2% above it is not.
    {
        SlipRatioState state;
        feed(state, 10, sample(4, 0.55f, 100.0f, 0.4f));
        CHECK(!updateSlipRatio(state, sample(4, 0.56f, 100.0f, 1.0f)).spinning);
        const auto spin = updateSlipRatio(state, sample(4, 0.65f, 100.0f, 1.0f));
        CHECK(spin.spinning);
        CHECK(spin.severity > 0.0f);
        CHECK(spin.severity < 0.10f);  // 18% over is just past the 15% trigger
    }

    // Severity grows with slip and saturates: half way to 75% over the
    // reference is about 0.5, and 75% over is a full cut.
    {
        SlipRatioState state;
        feed(state, 10, sample(4, 0.55f, 100.0f, 0.4f));
        const float half = updateSlipRatio(state, sample(4, 0.82f, 100.0f, 1.0f)).severity;
        const float full = updateSlipRatio(state, sample(4, 0.98f, 100.0f, 1.0f)).severity;
        CHECK(half > 0.35f && half < 0.65f);
        CHECK(full >= 0.99f);
    }

    // The reference is the median of the history, so a single frame of noise or
    // a shift-point dip cannot drag it down and fake a spin.
    {
        SlipRatioState state;
        feed(state, 12, sample(4, 0.55f, 100.0f, 0.4f));
        feed(state, 1, sample(4, 0.30f, 100.0f, 0.2f));  // one wild dip
        CHECK(!updateSlipRatio(state, sample(4, 0.58f, 100.0f, 1.0f)).spinning);
    }

    // Grip is learned per gear: fourth says nothing about second.
    {
        SlipRatioState state;
        feed(state, 10, sample(4, 0.55f, 100.0f, 0.4f));
        CHECK(!updateSlipRatio(state, sample(2, 0.65f, 30.0f, 1.0f)).spinning);
    }

    // A gear change drops the stability counter, so the first frames in a new
    // gear are not used as teaching material.
    {
        SlipRatioState state;
        feed(state, 10, sample(4, 0.55f, 100.0f, 0.4f));
        const auto justChanged =
            updateSlipRatio(state, sample(5, 0.40f, 110.0f, 0.4f));
        CHECK(!justChanged.spinning);
        CHECK(state.count[drivingoverhaul::slipGearSlot(5)] == 0);
    }

    // Reverse and neutral are not geared: never learn, never report.
    {
        SlipRatioState state;
        for (int i = 0; i < 10; ++i)
            CHECK(!updateSlipRatio(state, sample(0, 0.90f, 10.0f, 0.4f)).spinning);
    }

    // Too slow to trust the ratio (clutch slip, gear changes).
    {
        SlipRatioState state;
        feed(state, 10, sample(4, 0.20f, 15.0f, 0.4f));
        CHECK(!updateSlipRatio(state, sample(4, 0.60f, 15.0f, 1.0f)).spinning);
    }

    // Full throttle never teaches the reference: that is exactly when the tyres
    // light up, so a spinning sample must not become the baseline.
    {
        SlipRatioState state;
        for (int i = 0; i < 12; ++i)
            CHECK(!updateSlipRatio(state, sample(4, 0.80f, 100.0f, 1.0f)).spinning);
        CHECK(state.count[drivingoverhaul::slipGearSlot(4)] == 0);
    }

    // Coasting reports nothing, however odd the ratio looks.
    {
        SlipRatioState state;
        feed(state, 10, sample(4, 0.55f, 100.0f, 0.4f));
        CHECK(!updateSlipRatio(state, sample(4, 0.90f, 100.0f, 0.0f)).spinning);
    }

    return failures == 0 ? 0 : 1;
}
