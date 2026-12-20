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

    // Defaults: bumpers shift, the whole D-pad toggles a setting.
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultShiftUp),
                      "RB") == 0);
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultShiftDown),
                      "LB") == 0);
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultMode),
                      "D-pad up") == 0);
    CHECK(padButtonDown(0x0001, drivingoverhaul::kPadButtonDefaultMode));

    // The five defaults are distinct, so a fresh install needs no resolving.
    {
        int bindings[5] = {drivingoverhaul::kPadButtonDefaultShiftUp,
                           drivingoverhaul::kPadButtonDefaultShiftDown,
                           drivingoverhaul::kPadButtonDefaultMode,
                           drivingoverhaul::kPadButtonDefaultTc,
                           drivingoverhaul::kPadButtonDefaultSc};
        CHECK(drivingoverhaul::resolvePadButtonConflicts(bindings, 5) == 0);
        CHECK(bindings[0] == drivingoverhaul::kPadButtonDefaultShiftUp);
        CHECK(bindings[2] == drivingoverhaul::kPadButtonDefaultMode);
    }

    // A legacy INI has the mode toggle on RB, which the upshift now owns: the
    // settings binding yields and steps to the next free button (RS).
    {
        int bindings[5] = {0 /* RB up */, 1 /* LB down */, 0 /* RB mode */, 9, 8};
        CHECK(drivingoverhaul::resolvePadButtonConflicts(bindings, 5) == 1);
        CHECK(bindings[0] == 0);
        CHECK(bindings[1] == 1);
        CHECK(bindings[2] == 2);
        CHECK(bindings[3] == 9);
        CHECK(bindings[4] == 8);
    }

    // Shift down duplicating shift up: the later entry moves forward to the
    // next free button (RS), the earlier one keeps its button.
    {
        int bindings[5] = {1, 1, 10, 9, 8};
        CHECK(drivingoverhaul::resolvePadButtonConflicts(bindings, 5) == 1);
        CHECK(bindings[0] == 1);
        CHECK(bindings[1] == 2);
    }

    // Off never conflicts, however many actions are unbound.
    {
        int bindings[5] = {12, 12, 12, 12, 12};
        CHECK(drivingoverhaul::resolvePadButtonConflicts(bindings, 5) == 0);
        CHECK(bindings[3] == 12);
    }

    // Every real button taken: the duplicate is turned off instead of landing
    // on an action that already has one.
    {
        int bindings[13] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0};
        CHECK(drivingoverhaul::resolvePadButtonConflicts(bindings, 13) == 1);
        CHECK(bindings[12] == kPadButtonCount - 1);
    }

    return failures == 0 ? 0 : 1;
}
