#include "hud_text.h"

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

using drivingoverhaul::AssistMode;
using drivingoverhaul::AssistTag;
using drivingoverhaul::DriveMode;
using drivingoverhaul::GearFormat;

static char label[16] = {};

static const char* gear(int mode, int engaged, int first, bool known,
                        GearFormat format) {
    drivingoverhaul::gearLabel(mode, engaged, first, known, format, label,
                               sizeof(label));
    return label;
}

static bool tagVisible(AssistMode mode, bool cutting) {
    return drivingoverhaul::assistTag(mode, cutting).visible;
}

int main() {
    // Drive-mode selectors come from the INI as ints; anything out of range is
    // Normal, never a stray mode the HUD cannot spell.
    CHECK(drivingoverhaul::driveModeFromInt(0) == DriveMode::Normal);
    CHECK(drivingoverhaul::driveModeFromInt(1) == DriveMode::Sport);
    CHECK(drivingoverhaul::driveModeFromInt(2) == DriveMode::Manual);
    CHECK(drivingoverhaul::driveModeFromInt(7) == DriveMode::Normal);
    CHECK(drivingoverhaul::driveModeFromInt(-1) == DriveMode::Normal);

    // FloorNumber: the bar and gauge panels print the gear as a number, reverse
    // as R, and a placeholder while the gearbox is unidentified.
    CHECK(std::strcmp(gear(0, 3, 2, true, GearFormat::FloorNumber), "2") == 0);
    CHECK(std::strcmp(gear(0, 2, 2, true, GearFormat::FloorNumber), "1") == 0);
    CHECK(std::strcmp(gear(0, 1, 2, true, GearFormat::FloorNumber), "R") == 0);
    CHECK(std::strcmp(gear(0, 1, 2, false, GearFormat::FloorNumber), "--") ==
          0);

    // DriveMode: the same gear as D/S/Mn for the picture dials' LCD.
    CHECK(std::strcmp(gear(0, 3, 2, true, GearFormat::DriveMode), "D") == 0);
    CHECK(std::strcmp(gear(1, 3, 2, true, GearFormat::DriveMode), "S") == 0);
    CHECK(std::strcmp(gear(2, 4, 2, true, GearFormat::DriveMode), "M3") == 0);
    CHECK(std::strcmp(gear(2, 1, 2, true, GearFormat::DriveMode), "MR") == 0);
    CHECK(std::strcmp(gear(2, 4, 2, false, GearFormat::DriveMode), "--") == 0);

    // The gear text reports whether the gearbox was known at all.
    CHECK(!drivingoverhaul::gearLabel(0, 3, 2, false, GearFormat::DriveMode,
                                      label, sizeof(label)));
    CHECK(drivingoverhaul::gearLabel(0, 3, 2, true, GearFormat::DriveMode,
                                     label, sizeof(label)));

    // A tag is shown while the assist cuts, standing while it is switched off,
    // and hidden while it is enabled but idle. Default means "the game's own
    // behaviour", so it has no tag either.
    CHECK(!tagVisible(AssistMode::Normal, false));
    CHECK(tagVisible(AssistMode::Normal, true));
    CHECK(!tagVisible(AssistMode::Sport, false));
    CHECK(tagVisible(AssistMode::Sport, true));
    CHECK(!tagVisible(AssistMode::Default, true));
    CHECK(tagVisible(AssistMode::Off, false));

    const AssistTag off = drivingoverhaul::assistTag(AssistMode::Off, true);
    CHECK(off.visible && off.off);
    const AssistTag active =
        drivingoverhaul::assistTag(AssistMode::Normal, true);
    CHECK(active.visible && !active.off);
    const AssistTag idle =
        drivingoverhaul::assistTag(AssistMode::Normal, false);
    CHECK(!idle.visible && !idle.off);

    // Colours: amber blinking while it cuts, red while it is off, and the
    // brighter red the AMG2 screen asks for.
    CHECK(drivingoverhaul::assistTagColour(idle, true) == 0);
    CHECK(drivingoverhaul::assistTagColour(active, true) ==
          drivingoverhaul::kLampOnColour);
    CHECK(drivingoverhaul::assistTagColour(active, false) ==
          drivingoverhaul::kLampDimColour);
    CHECK(drivingoverhaul::assistTagColour(off, false) ==
          drivingoverhaul::kLampOffColour);
    CHECK(drivingoverhaul::assistTagColour(
              off, true, drivingoverhaul::kLampOffColourBright) ==
          drivingoverhaul::kLampOffColourBright);

    // Chip accents and short labels carry the same mode table for the panel and
    // the picture styles: Default/Normal/Sport/Off.
    CHECK(drivingoverhaul::assistColour(0) == 0x7A8494FFu);
    CHECK(drivingoverhaul::assistColour(1) == 0x32D74BFFu);
    CHECK(drivingoverhaul::assistColour(2) == 0xFF8C00FFu);
    CHECK(drivingoverhaul::assistColour(3) == 0xFF453AFFu);
    CHECK(std::strcmp(drivingoverhaul::assistShortName(0), "D") == 0);
    CHECK(std::strcmp(drivingoverhaul::assistShortName(1), "N") == 0);
    CHECK(std::strcmp(drivingoverhaul::assistShortName(2), "S") == 0);
    CHECK(std::strcmp(drivingoverhaul::assistShortName(3), "OFF") == 0);

    return failures == 0 ? 0 : 1;
}
