#include "pad_buttons.h"

#include <cstdio>
#include <cstring>

static int failures = 0;

#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

int main() {
    using drivingoverhaul::kPadButtonCount;
    using drivingoverhaul::padButtonDown;
    using drivingoverhaul::padButtonIndexFromInt;
    using drivingoverhaul::padButtonName;

    // The first entry is the default and must be RB.
    CHECK(std::strcmp(padButtonName(0), "RB") == 0);

    // XInput masks: RB 0x0200, LB 0x0100, Y 0x8000, A 0x1000.
    CHECK(padButtonDown(0x0200, 0));
    CHECK(!padButtonDown(0x0100, 0));
    CHECK(padButtonDown(0x0100, 1));
    CHECK(padButtonDown(0x8000, 4));
    CHECK(padButtonDown(0x1000, 7));

    // D-pad entries: down 0x0002, up 0x0001, left 0x0004, right 0x0008.
    CHECK(padButtonDown(0x0002, drivingoverhaul::kPadButtonDefaultTc));
    CHECK(padButtonDown(0x0008, drivingoverhaul::kPadButtonDefaultSc));
    CHECK(padButtonDown(0x0001, 10));
    CHECK(padButtonDown(0x0004, 11));
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultTc),
                      "D-pad down") == 0);
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultSc),
                      "D-pad right") == 0);

    // "Off" (last entry) is never down, even with every bit set.
    const int off = kPadButtonCount - 1;
    CHECK(!padButtonDown(0xFFFF, off));
    CHECK(std::strcmp(padButtonName(off), "Off") == 0);

    // Out-of-range indices clamp to the default rather than reading OOB.
    CHECK(padButtonIndexFromInt(-3) == 0);
    CHECK(padButtonIndexFromInt(999) == kPadButtonCount - 1);
    CHECK(padButtonIndexFromInt(2) == 2);

    // Every button has a name.
    for (int i = 0; i < kPadButtonCount; ++i)
        CHECK(padButtonName(i) != nullptr && padButtonName(i)[0] != '\0');

    return failures == 0 ? 0 : 1;
}
