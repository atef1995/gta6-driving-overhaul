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

    sportshifts::ShiftConfig custom{0.40f, 0.90f, 0.20f, false};
    CHECK(!sportshifts::shouldHoldGear(input(2, 1, 0.50f, 0.10f, false), custom));
    CHECK(sportshifts::shouldHoldGear(input(2, 1, 0.50f, 0.80f, false), custom));
    CHECK(!sportshifts::shouldHoldGear(input(1, 1, 0.50f, 0.80f, false), custom));

    sportshifts::ShiftConfig firstGear{0.32f, 0.85f, 0.08f, true};
    CHECK(sportshifts::shouldHoldGear(input(1, 1, 0.50f, 0.80f, false), firstGear));

    return failures == 0 ? 0 : 1;
}
