#pragma once

// One line of help per settings row, shown as a tooltip under the F11 panel for
// whatever row is selected. Ids match the item numbers in menu_items.h; adding a
// row there without adding it here leaves the player with a blank tooltip, which
// menu_help_tests catches.

#include <cstring>

namespace drivingoverhaul {

inline constexpr int kMenuHelpCount = 54;
inline constexpr int kMenuHelpMaxChars = 56;

inline const char* menuItemHelp(int item) {
    switch (item) {
    case 0:
        return "Normal is stock. Sport holds upshifts to a throttle-scaled RPM "
               "target. Manual gives you the shifts.";
    case 1:
        return "Sport holds a gear until the revs reach this share of the "
               "redline. Lower it to shift sooner.";
    case 2:
        return "Top end of the same range. The closer to 1.00, the longer "
               "Sport "
               "holds the gear.";
    case 3:
        return "Throttle below this counts as coasting, so Sport lets the "
               "stock "
               "gearbox do the shifting.";
    case 4:
        return "Hold first gear instead of letting the game clutch out from a "
               "standstill.";
    case 5:
        return "Key that shifts up in Manual. Enter, then press the key. Esc "
               "cancels.";
    case 6:
        return "Key that shifts down in Manual. A shift that would pass the "
               "redline is refused.";
    case 7:
        return "Draw the driving HUD. F9 toggles it in game.";
    case 8:
        return "Default leaves the game alone. Normal cuts hard on wheelspin, "
               "Sport cuts later, Off disables the cut.";
    case 9:
        return "Trims engine power when the car slides. Normal is stricter "
               "than "
               "Sport; Off disables it.";
    case 11:
        return "Key that shows and hides the HUD.";
    case 12:
        return "Write a 10 Hz CSV next to the INI, for tuning the assists with "
               "real numbers.";
    case 13:
        return "Show the dev overlay: model id, camera offsets and the readout "
               "placement guide. U/J, H/K, I/N move the camera.";
    case 14:
        return "Power multiplier traction control applies in Normal. Lower "
               "cuts "
               "harder.";
    case 15:
        return "The same for Sport. Keep it above Normal so Sport stays the "
               "looser assist.";
    case 16:
        return "Slip angle in degrees at which stability control starts "
               "trimming power in Normal.";
    case 17:
        return "Slip angle for Sport. Higher means the car slides further "
               "before "
               "it is trimmed.";
    case 18:
        return "Bar, Gauge, or one of the pictures: M5 dial, BMW M5 cluster, "
               "M5 twin, AMG dial and AMG cluster. M5 dial and M5 twin use "
               "dial_m5.png as the speedometer, BMW M5 cluster uses "
               "dial_cluster.png, M5 twin adds dial_tacho.png with the fuel "
               "and "
               "the clock, AMG dial uses dial_amg.png, and AMG cluster uses "
               "dial_amg2.png with a gear selector and a centre screen.";
    case 19:
        return "Put every setting in this menu back to its default and save.";
    case 20:
        return "Hold LT and RT at a standstill to sit on Launch RPM, then "
               "release "
               "the brake to go.";
    case 21:
        return "Target revs for launch control, as a share of the redline.";
    case 33:
        return "Scale the car's own low-speed traction loss while a launch is "
               "held, so it bites instead of spinning. 1.00 is stock.";
    case 22:
        return "Auto follows the game's own metric setting.";
    case 34:
        return "Quickest 0-100 km/h of this session, with the settings that "
               "set it.";
    case 35:
        return "The launch grip and launch RPM behind that best 0-100.";
    case 36:
        return "Drive mode and traction mode behind that best 0-100.";
    case 37:
        return "Quickest rolling 100-200 km/h pull of this session.";
    case 38:
        return "The launch grip and launch RPM behind that best 100-200.";
    case 39:
        return "Drive mode and traction mode behind that best 100-200.";
    case 40:
        return "Launches timed this session. One lifted before 60 km/h does "
               "not count.";
    case 42:
        return "Shortest stop from 100 km/h this session, with the brake "
               "settings behind it.";
    case 43:
        return "The brake strength and bias behind that best stop.";
    case 41:
        return "Forget this session's bests and start the log again.";
    case 46:
        return "Show each finished launch and stop on screen and in the log. "
               "Off by default; the Log tab keeps the bests either way.";
    case 45:
        return "Lets a strength above 1.50 keep biting by trimming speed. Off "
               "leaves the car's own brakes and tyres to it.";
    case 44:
        return "How far a driven wheel must outrun the road before traction "
               "control cuts, 0.05-0.50. Lower cuts sooner and costs time.";
    case 23:
        return "Scales the car's own brake force, 0.50 to 3.00. Past about "
               "1.50 "
               "the tyres are the limit and the stop gets longer, not shorter.";
    case 24:
        return "Moves the car's own front/rear brake split: -1 rear, +1 front. "
               "Stock stops shortest, so this is for balance, not distance.";
    case 25:
        return "Locks the TC and SC pad shortcuts so they cannot be changed by "
               "accident while driving. The menu rows keep working.";
    case 31:
        return "Size of the picture dials, 0.50 to 1.50. Only the image styles "
               "use it; the drawn gauges have their own footprint.";
    case 32:
        return "Which corner the picture dials sit in. Applies to the Twin "
               "pair.";
    case 26:
        return "Pad button that cycles the drive mode while driving.";
    case 27:
        return "Pad button that cycles traction control.";
    case 28:
        return "Pad button that cycles stability control.";
    case 29:
        return "Pad button that shifts up in Manual.";
    case 30:
        return "Pad button that shifts down in Manual.";
    case 47:
        return "Key that shows the bonnet view. Place it in dev mode, one car at a "
               "time.";
    case 48:
        return "Key that shows the seat view: the head is hidden and the hands "
               "stay on the wheel.";
    case 49:
        return "Key that shows the interior view, the camera you place by hand "
               "anywhere in the cabin.";
    case 53:
        return "How far back the chase view sits: Close, Normal, Far or Long. "
               "Dev mode nudges it per car instead.";
    case 52:
        return "Throw away this car's saved camera placements, so the views go "
               "back to their defaults. The rest of the car is untouched.";
    case 51:
        return "Key that shows the chase view: behind the car, turning with its "
               "heading.";
    case 50:
        return "Key that flips the game's own first-person mode, the way out of a "
               "first-person car.";
    default:
        return "";
    }
}

// Greedy word wrap into `lines`, each at most maxChars characters. Long words are
// hard-broken. Returns how many lines were written (0 when the text is empty),
// never more than maxLines: text past the last line is dropped, so author the
// strings to fit.
inline int wrapHelp(const char* text, char lines[][kMenuHelpMaxChars],
                    int maxLines, int maxChars = 52) {
    if (text == nullptr || maxLines <= 0 || maxChars <= 1)
        return 0;
    if (maxChars >= kMenuHelpMaxChars)
        maxChars = kMenuHelpMaxChars - 1;

    int written = 0;
    const char* cursor = text;
    while (*cursor != '\0' && written < maxLines) {
        while (*cursor == ' ')
            ++cursor;
        if (*cursor == '\0')
            break;

        // Measure up to the last space that still fits.
        int fit = 0;
        int lastSpace = -1;
        while (cursor[fit] != '\0' && fit < maxChars) {
            if (cursor[fit] == ' ')
                lastSpace = fit;
            ++fit;
        }

        int take = fit;
        if (cursor[fit] != '\0') {
            if (lastSpace > 0)
                take = lastSpace;
            else if (fit == 0)
                take = 1;
        }

        int n = 0;
        while (n < take && cursor[n] != '\0') {
            lines[written][n] = cursor[n];
            ++n;
        }
        // Never leave a dangling space at the break.
        while (n > 0 && lines[written][n - 1] == ' ')
            --n;
        lines[written][n] = '\0';
        ++written;

        cursor += take;
        while (*cursor == ' ')
            ++cursor;
    }
    return written;
}

}  // namespace drivingoverhaul
