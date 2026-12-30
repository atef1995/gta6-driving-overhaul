#include "hold_repeat.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

int main() {
    using namespace drivingoverhaul;

    // A tap is one move and nothing else: under the delay, even with the
    // interval long past, nothing repeats.
    CHECK(!holdRepeatDue(0, 0));
    CHECK(!holdRepeatDue(500, 500));
    CHECK(!holdRepeatDue(kHoldRepeatDelayMs - 1, 5000));

    // A second down, and the slide starts at the interval.
    CHECK(holdRepeatDue(kHoldRepeatDelayMs, kHoldRepeatIntervalMs));
    CHECK(holdRepeatDue(kHoldRepeatDelayMs + 500, 500));
    CHECK(!holdRepeatDue(kHoldRepeatDelayMs, kHoldRepeatIntervalMs - 1));

    // Interval shorter than a frame is not a slide, it is a jump: keep the
    // constant at least a frame apart.
    CHECK(kHoldRepeatIntervalMs >= 16);
    CHECK(kHoldRepeatDelayMs >= 500);

    return failures == 0 ? 0 : 1;
}
