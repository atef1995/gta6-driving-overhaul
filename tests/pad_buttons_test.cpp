#include "pad_buttons.h"

#include <cstdio>
#include <cstring>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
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

    // Defaults: B and X shift, RB keeps cycling the drive mode and the D-pad
    // keeps the assists.
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultShiftUp),
                      "B") == 0);
    CHECK(
        std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultShiftDown),
                    "X") == 0);
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonDefaultMode),
                      "RB") == 0);
    CHECK(padButtonDown(0x2000, drivingoverhaul::kPadButtonDefaultShiftUp));
    CHECK(padButtonDown(0x4000, drivingoverhaul::kPadButtonDefaultShiftDown));

    // Menu control: B is the modifier, A is Enter and B+A opens/closes.
    using drivingoverhaul::padButtonMask;
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonMenuModifier),
                      "B") == 0);
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonMenuButton),
                      "A") == 0);
    CHECK(padButtonDown(0x2000, drivingoverhaul::kPadButtonMenuModifier));
    CHECK(padButtonDown(0x1000, drivingoverhaul::kPadButtonMenuButton));
    CHECK(drivingoverhaul::kPadButtonMenuModifier !=
          drivingoverhaul::kPadButtonMenuButton);

    // The menu may only use buttons blockGameInput(VH_BLOCK_PAD_NAV) can keep
    // from the game: A, B and the d-pad. Anything else (RB fires the weapon on
    // foot) leaks into the game. Guards against a future "nicer" rebind.
    const int menuMasks[] = {
        padButtonMask(drivingoverhaul::kPadButtonMenuModifier),
        padButtonMask(drivingoverhaul::kPadButtonMenuButton),
        padButtonMask(drivingoverhaul::kPadButtonMenuUp),
        padButtonMask(drivingoverhaul::kPadButtonMenuDown),
        padButtonMask(drivingoverhaul::kPadButtonMenuLeft),
        padButtonMask(drivingoverhaul::kPadButtonMenuRight)};
    for (int mask : menuMasks)
        CHECK(mask == 0x1000 || mask == 0x2000 || (mask & 0x000F) != 0);

    // The five defaults are distinct, so a fresh install and every settings
    // file written before the shifts existed load without a move. Order is
    // priority: mode, TC, SC, then the shifts.
    {
        int bindings[5] = {drivingoverhaul::kPadButtonDefaultMode,
                           drivingoverhaul::kPadButtonDefaultTc,
                           drivingoverhaul::kPadButtonDefaultSc,
                           drivingoverhaul::kPadButtonDefaultShiftUp,
                           drivingoverhaul::kPadButtonDefaultShiftDown};
        CHECK(drivingoverhaul::resolvePadButtonConflicts(bindings, 5) == 0);
        CHECK(bindings[0] == drivingoverhaul::kPadButtonDefaultMode);
        CHECK(bindings[3] == drivingoverhaul::kPadButtonDefaultShiftUp);
        CHECK(bindings[4] == drivingoverhaul::kPadButtonDefaultShiftDown);
    }

    // The mode toggle moved onto B, which the upshift owns: the later entry
    // steps forward to the next free button (X) and the one after it (A).
    {
        int bindings[5] = {5 /* B mode */, 9, 8, 5 /* B up */, 6 /* X down */};
        CHECK(drivingoverhaul::resolvePadButtonConflicts(bindings, 5) == 2);
        CHECK(bindings[0] == 5);
        CHECK(bindings[3] == 6);
        CHECK(bindings[4] == 7);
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

    // On foot the pad may only open and close the menu: the driving bindings
    // and the menu's own d-pad/A are dropped, so walking cannot change (and
    // save) a setting.
    CHECK(!drivingoverhaul::padDrivingActionsAllowed(false, false, false));
    CHECK(!drivingoverhaul::padDrivingActionsAllowed(false, true, false));
    CHECK(drivingoverhaul::padDrivingActionsAllowed(true, false, false));
    CHECK(!drivingoverhaul::padDrivingActionsAllowed(true, true, false));
    CHECK(!drivingoverhaul::padDrivingActionsAllowed(true, false, true));
    CHECK(!drivingoverhaul::padMenuEditAllowed(false));
    CHECK(drivingoverhaul::padMenuEditAllowed(true));

    // RS is where the game puts look-back, and it only belongs to us while our
    // own script camera is the one rendering.
    CHECK(drivingoverhaul::kPadButtonHoodLookBack == 2);
    CHECK(std::strcmp(padButtonName(drivingoverhaul::kPadButtonHoodLookBack),
                      "RS") == 0);
    CHECK(padButtonDown(0x0080, drivingoverhaul::kPadButtonHoodLookBack));
    CHECK(!padButtonDown(0x0040, drivingoverhaul::kPadButtonHoodLookBack));
    CHECK(drivingoverhaul::padLookBackAllowed(true, false, true));
    CHECK(!drivingoverhaul::padLookBackAllowed(false, false, true));
    CHECK(!drivingoverhaul::padLookBackAllowed(true, true, true));
    CHECK(!drivingoverhaul::padLookBackAllowed(true, false, false));

    return failures == 0 ? 0 : 1;
}
