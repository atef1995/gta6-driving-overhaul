#include "policy.h"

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

static bool near(float a, float b, float tolerance = 0.01f) {
    return std::fabs(a - b) <= tolerance;
}

static drivingoverhaul::ShiftInput input(int engaged, int first, float rpm,
                                         float throttle, bool shifting) {
    drivingoverhaul::ShiftInput in;
    in.engagedGear = engaged;
    in.firstGear = first;
    in.rpmShare = rpm;
    in.throttle = throttle;
    in.shiftUnderway = shifting;
    return in;
}

int main() {
    CHECK(drivingoverhaul::shouldHoldGear(input(3, 1, 0.50f, 0.80f, false)));
    CHECK(!drivingoverhaul::shouldHoldGear(input(3, 1, 0.75f, 0.80f, false)));
    CHECK(!drivingoverhaul::shouldHoldGear(input(3, 1, 0.50f, 0.05f, false)));
    CHECK(!drivingoverhaul::shouldHoldGear(input(0, 1, 0.50f, 0.80f, false)));
    CHECK(!drivingoverhaul::shouldHoldGear(input(3, 1, 0.50f, 0.80f, true)));
    CHECK(drivingoverhaul::shouldHoldGear(input(3, 1, 0.84f, 2.0f, false)));
    CHECK(!drivingoverhaul::shouldHoldGear(input(3, 1, 0.86f, 2.0f, false)));
    CHECK(!drivingoverhaul::shouldHoldGear(input(3, 1, NAN, 0.80f, false)));

    drivingoverhaul::ShiftConfig custom{0.40f, 0.90f, 0.20f, false};
    CHECK(!drivingoverhaul::shouldHoldGear(input(2, 1, 0.50f, 0.10f, false),
                                           custom));
    CHECK(drivingoverhaul::shouldHoldGear(input(2, 1, 0.50f, 0.80f, false),
                                          custom));
    CHECK(!drivingoverhaul::shouldHoldGear(input(1, 1, 0.50f, 0.80f, false),
                                           custom));

    drivingoverhaul::ShiftConfig firstGear{0.32f, 0.85f, 0.08f, true};
    CHECK(drivingoverhaul::shouldHoldGear(input(1, 1, 0.50f, 0.80f, false),
                                          firstGear));

    // The check-engine light: a healthy engine is 1000, so anything under 85% of
    // that has taken real damage. A dead engine (0 or below) and a reading that
    // did not arrive (NaN) are handled explicitly - the light must not blink on
    // because a native returned nothing.
    CHECK(!drivingoverhaul::engineWarnOn(1000.0f));
    CHECK(!drivingoverhaul::engineWarnOn(999.5f));
    CHECK(!drivingoverhaul::engineWarnOn(860.0f));
    CHECK(drivingoverhaul::engineWarnOn(840.0f));
    CHECK(drivingoverhaul::engineWarnOn(600.0f));
    CHECK(drivingoverhaul::engineWarnOn(0.0f));
    CHECK(drivingoverhaul::engineWarnOn(-5.0f));
    CHECK(!drivingoverhaul::engineWarnOn(std::nanf("")));
    // The threshold is a named share, so a tune is one constant.
    CHECK(drivingoverhaul::engineWarnOn(999.0f * 0.84f));
    CHECK(!drivingoverhaul::engineWarnOn(999.0f * 0.87f));

    // The build announces its own scale: a 0..1 share and the GTA V 0..1000
    // health both mean the same thing. Treating a healthy 1.0 as 1/1000 lit the
    // lamp on every car in the drive.
    CHECK(!drivingoverhaul::engineWarnOn(1.0f));
    CHECK(!drivingoverhaul::engineWarnOn(0.95f));
    CHECK(drivingoverhaul::engineWarnOn(0.80f));
    CHECK(drivingoverhaul::engineWarnOn(0.0f));
    CHECK(near(drivingoverhaul::engineHealthShare(1.0f), 1.0f));
    CHECK(near(drivingoverhaul::engineHealthShare(1000.0f), 1.0f, 0.01f));
    CHECK(near(drivingoverhaul::engineHealthShare(500.0f), 0.5f, 0.01f));
    CHECK(near(drivingoverhaul::engineHealthShare(0.5f), 0.5f));

    return failures == 0 ? 0 : 1;
}
