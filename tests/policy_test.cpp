#include "policy.h"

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

static sportshifts::ShiftInput input(int engaged, int first, float rpm,
                                     float throttle, bool shifting) {
    sportshifts::ShiftInput in;
    in.engagedGear = engaged;
    in.firstGear = first;
    in.rpmShare = rpm;
    in.throttle = throttle;
    in.shiftUnderway = shifting;
    return in;
}

int main() {
    CHECK(sportshifts::shouldHoldGear(input(3, 1, 0.50f, 0.80f, false)));
    CHECK(!sportshifts::shouldHoldGear(input(3, 1, 0.75f, 0.80f, false)));
    CHECK(!sportshifts::shouldHoldGear(input(3, 1, 0.50f, 0.05f, false)));
    CHECK(!sportshifts::shouldHoldGear(input(0, 1, 0.50f, 0.80f, false)));
    CHECK(!sportshifts::shouldHoldGear(input(3, 1, 0.50f, 0.80f, true)));
    CHECK(sportshifts::shouldHoldGear(input(3, 1, 0.84f, 2.0f, false)));
    CHECK(!sportshifts::shouldHoldGear(input(3, 1, 0.86f, 2.0f, false)));
    CHECK(!sportshifts::shouldHoldGear(input(3, 1, NAN, 0.80f, false)));

    return failures == 0 ? 0 : 1;
}
