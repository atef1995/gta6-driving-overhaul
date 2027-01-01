#include "menu.h"

#include "assists.h"
#include "camera_profiles.h"
#include "config.h"
#include "hud_layout.h"
#include "hud_text.h"
#include "menu_help.h"
#include "menu_items.h"
#include "pad_buttons.h"
#include "plugin_state.h"

#include <cmath>
#include <cstdio>
#include <cstring>

// The settings panel. Every row is a stable item id in a tab table; the label,
// the value, the adjustment and the action are looked up by that id, which is
// what keeps "Press..." bindings and Reset defaults from hitting the wrong row
// when a row is inserted. The ids and the tab table live in menu_items.h, so a
// test can walk them.
namespace drivingoverhaul {

int pageItemCount(int page) {
    if (page < 0 || page >= kPageCount)
        return 0;
    return kPageLayouts[page].count;
}

int pageItemAt(int page, int index) {
    if (page < 0 || page >= kPageCount || index < 0)
        return -1;
    return index < kPageLayouts[page].count ? kPageLayouts[page].lines[index]
                                            : -1;
}

// The first selectable row at or after `index`, wrapping once. Titles are lines
// but not rows, so the cursor is never left sitting on one.
int nextSettingRow(int page, int index, int step) {
    const int count = pageItemCount(page);
    if (count <= 0 || step == 0)
        return 0;
    for (int i = 0; i < count; ++i) {
        index = ((index + step) % count + count) % count;
        if (isSettingRow(pageItemAt(page, index)))
            return index;
    }
    return index;
}

void scrollToSelection() {
    const int page = g_menuPage.load(std::memory_order_relaxed);
    const int count = pageItemCount(page);
    if (count <= 0) {
        g_menuIndex.store(0, std::memory_order_relaxed);
        g_menuScroll.store(0, std::memory_order_relaxed);
        return;
    }

    int selected = g_menuIndex.load(std::memory_order_relaxed);
    if (selected < 0)
        selected = 0;
    if (selected > count - 1)
        selected = count - 1;
    if (!isSettingRow(pageItemAt(page, selected)))
        selected = nextSettingRow(page, selected, 1);

    int offset = g_menuScroll.load(std::memory_order_relaxed);
    if (selected < offset)
        offset = selected;
    if (selected >= offset + kMenuVisibleRows)
        offset = selected - kMenuVisibleRows + 1;

    const int maxOffset =
        count > kMenuVisibleRows ? count - kMenuVisibleRows : 0;
    if (offset < 0)
        offset = 0;
    if (offset > maxOffset)
        offset = maxOffset;

    g_menuIndex.store(selected, std::memory_order_relaxed);
    g_menuScroll.store(offset, std::memory_order_relaxed);
}

void moveMenuSelection(int delta) {
    const int page = g_menuPage.load(std::memory_order_relaxed);
    const int count = pageItemCount(page);
    if (count <= 0 || delta == 0)
        return;
    g_menuIndex.store(
        nextSettingRow(page, g_menuIndex.load(std::memory_order_relaxed),
                       delta > 0 ? 1 : -1),
        std::memory_order_relaxed);
    scrollToSelection();
}

void changeMenuTab(int delta) {
    const int page = g_menuPage.load(std::memory_order_relaxed);
    int next = (page + delta) % kPageCount;
    if (next < 0)
        next += kPageCount;
    g_menuPage.store(next, std::memory_order_relaxed);
    g_menuIndex.store(0, std::memory_order_relaxed);
    g_menuScroll.store(0, std::memory_order_relaxed);
    // Every tab opens on a title line, so put the cursor on the first row under
    // it instead of leaving it on the title.
    scrollToSelection();
}

int currentMenuItem() {
    return pageItemAt(g_menuPage.load(std::memory_order_relaxed),
                      g_menuIndex.load(std::memory_order_relaxed));
}

void handleMenuPadToggle(const VhPad& pad, bool seated) {
    static bool aHeld = false;
    const bool modifier = drivingoverhaul::padButtonDown(
        pad.buttons, drivingoverhaul::kPadButtonMenuModifier);
    const bool aDown = drivingoverhaul::padButtonDown(
        pad.buttons, drivingoverhaul::kPadButtonMenuButton);
    if (aDown && !aHeld && modifier) {
        const bool open = !g_menuOpen.load(std::memory_order_relaxed);
        g_menuOpen.store(open, std::memory_order_relaxed);
        blockGameInput(VH_BLOCK_PAD_NAV);
        // Say it out loud. Otherwise the menu opens on foot, ignores the d-pad
        // and looks broken rather than gated.
        if (open && !seated)
            notify("Driving Overhaul: sit in a car to change settings");
    }
    aHeld = aDown;
}

void handleMenuPad(const VhPad& pad, bool seated) {
    blockGameInput(VH_BLOCK_PAD_NAV);

    // Edits need a car. On foot the presses are still consumed and their edges
    // tracked, so a button held while walking cannot fire the moment the player
    // gets in, but nothing changes.
    const bool editAllowed = drivingoverhaul::padMenuEditAllowed(seated);

    struct MenuPadButton {
        int index;
        bool held;
    };
    static MenuPadButton buttons[] = {
        {drivingoverhaul::kPadButtonMenuUp, false},
        {drivingoverhaul::kPadButtonMenuDown, false},
        {drivingoverhaul::kPadButtonMenuLeft, false},
        {drivingoverhaul::kPadButtonMenuRight, false},
        {drivingoverhaul::kPadButtonMenuButton, false}};

    // Everything here rides on B, one of the pad buttons ViceHook blocks from
    // the game while the menu is open. RB/LB are not blockable - a bumper tab
    // means a fired weapon on foot - so the bumpers stay out of the menu.
    const bool modifier = drivingoverhaul::padButtonDown(
        pad.buttons, drivingoverhaul::kPadButtonMenuModifier);
    const bool tabModifier = modifier;
    for (MenuPadButton& button : buttons) {
        const bool down =
            drivingoverhaul::padButtonDown(pad.buttons, button.index);
        // Attempting a change on foot says why nothing happened, once every few
        // seconds rather than on every press.
        if (down && !button.held && !editAllowed) {
            static uint64_t lastNotice = 0;
            const uint64_t now = GetTickCount64();
            if (now - lastNotice > 3000) {
                lastNotice = now;
                notify("Driving Overhaul: sit in a car to change settings");
            }
        }
        if (down && !button.held && editAllowed) {
            if (button.index == drivingoverhaul::kPadButtonMenuUp)
                moveMenuSelection(-1);
            else if (button.index == drivingoverhaul::kPadButtonMenuDown)
                moveMenuSelection(1);
            else if (button.index == drivingoverhaul::kPadButtonMenuLeft) {
                if (tabModifier)
                    changeMenuTab(-1);
                else if (!modifier)
                    adjustMenuItem(currentMenuItem(), -1);
            } else if (button.index == drivingoverhaul::kPadButtonMenuRight) {
                if (tabModifier)
                    changeMenuTab(1);
                else if (!modifier)
                    adjustMenuItem(currentMenuItem(), 1);
            } else if (!modifier)
                // RB+A is the open/close toggle and is handled before this, so
                // A only lands here as Enter.
                activateMenuItem(currentMenuItem(), true);
        }
        button.held = down;
    }
}

void drawMenu() {
    const float x = 0.03f;
    const float y = 0.13f;
    const float w = 0.44f;
    const float h = 0.36f;

    drawRect(x - 0.003f, y - 0.003f, w + 0.006f, h + 0.006f, 0x000000B0);
    drawRect(x, y, w, h, 0x0B0D10F2);
    drawRect(x, y, w, 0.003f, 0xE8C56AFF);
    drawText("Driving Overhaul", x + 0.014f, y + 0.012f, 0.022f, 0xFFFFFFFF, 0);
    drawText("SETTINGS", x + w - 0.014f, y + 0.014f, 0.008f, 0x7A8494FF, 2);

    const int page = g_menuPage.load(std::memory_order_relaxed);
    const float tabX = x + 0.012f;
    const float tabW = (w - 0.024f) / static_cast<float>(kPageCount);
    for (int p = 0; p < kPageCount; ++p) {
        const float tx = tabX + static_cast<float>(p) * tabW;
        const bool active = p == page;
        drawRect(tx, y + 0.040f, tabW - 0.004f, 0.020f,
                 active ? 0xE8C56AFF : 0x1A1E24EE);
        drawText(kPageNames[p], tx + (tabW - 0.004f) * 0.5f, y + 0.044f, 0.012f,
                 active ? 0x101418FF : 0xAFC0D6FF, 1);
    }

    const int selected = g_menuIndex.load(std::memory_order_relaxed);
    const int binding = g_bindingItem.load(std::memory_order_relaxed);
    const int count = pageItemCount(page);
    const int scroll = g_menuScroll.load(std::memory_order_relaxed);
    const int lastVisible =
        scroll + kMenuVisibleRows > count ? count : scroll + kMenuVisibleRows;
    for (int i = scroll; i < lastVisible; ++i) {
        const int item = pageItemAt(page, i);
        const float lineY =
            y + 0.078f + static_cast<float>(i - scroll) * 0.030f;
        // A section title: a label over the rows it groups, never selectable, so
        // no highlight and no value column.
        if (isSectionHeader(item)) {
            drawText(sectionTitleText(item), x + 0.020f, lineY + 0.002f, 0.010f,
                     0xE8C56AFF, 0);
            drawRect(x + 0.020f, lineY + 0.021f, w - 0.040f, 0.001f,
                     0x2B2E33FF);
            continue;
        }
        if (i == selected)
            drawRect(x + 0.008f, lineY - 0.003f, w - 0.016f, 0.026f,
                     0x1C222BFF);
        if (i == selected)
            drawRect(x + 0.008f, lineY - 0.003f, 0.003f, 0.026f, 0xE8C56AFF);

        char value[32] = {};
        char labelBuffer[32] = {};
        const char* label = "";
        switch (item) {
        case 0:
            label = "Drive mode";
            std::snprintf(
                value, sizeof(value), "%s",
                driveModeName(g_mode.load(std::memory_order_relaxed)));
            break;
        case 1:
            label = "Min shift RPM";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_minRpm.load(std::memory_order_relaxed));
            break;
        case 2:
            label = "Max shift RPM";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_maxRpm.load(std::memory_order_relaxed));
            break;
        case 3:
            label = "Throttle floor";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_throttleFloor.load(std::memory_order_relaxed));
            break;
        case 4:
            label = "Hold first gear";
            std::snprintf(
                value, sizeof(value), "%s",
                g_holdFirstGear.load(std::memory_order_relaxed) ? "Yes" : "No");
            break;
        case 5:
            label = "Upshift key";
            if (binding == 5)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(
                    value, sizeof(value), "%s",
                    keyLabel(g_upshiftKey.load(std::memory_order_relaxed),
                             labelBuffer, sizeof(labelBuffer)));
            break;
        case 6:
            label = "Downshift key";
            if (binding == 6)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(
                    value, sizeof(value), "%s",
                    keyLabel(g_downshiftKey.load(std::memory_order_relaxed),
                             labelBuffer, sizeof(labelBuffer)));
            break;
        case 7:
            label = "Show HUD";
            std::snprintf(value, sizeof(value), "%s",
                          g_showHud.load(std::memory_order_relaxed) ? "Yes"
                                                                    : "No");
            break;
        case 8:
            label = "Traction control";
            std::snprintf(
                value, sizeof(value), "%s",
                drivingoverhaul::assistModeName(
                    drivingoverhaul::assistModeFromInt(g_tcMode.load())));
            break;
        case 9:
            label = "Stability control";
            std::snprintf(
                value, sizeof(value), "%s",
                drivingoverhaul::assistModeName(
                    drivingoverhaul::assistModeFromInt(g_scMode.load())));
            break;
        case 11:
            label = "HUD key";
            if (binding == 11)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_hudKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 12:
            label = "Telemetry log";
            std::snprintf(value, sizeof(value), "%s",
                          g_telemetryEnabled.load(std::memory_order_relaxed)
                              ? "Yes"
                              : "No");
            break;
        case 13:
            label = "Dev mode";
            std::snprintf(value, sizeof(value), "%s",
                          g_devMode.load(std::memory_order_relaxed) ? "Yes"
                                                                    : "No");
            break;
        case 14:
            label = "TC cut Normal";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_tcCutNormal.load(std::memory_order_relaxed));
            break;
        case 15:
            label = "TC cut Sport";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_tcCutSport.load(std::memory_order_relaxed));
            break;
        case 16:
            label = "SC slip Normal";
            std::snprintf(value, sizeof(value), "%.1f",
                          g_scSlipNormal.load(std::memory_order_relaxed));
            break;
        case 17:
            label = "SC slip Sport";
            std::snprintf(value, sizeof(value), "%.1f",
                          g_scSlipSport.load(std::memory_order_relaxed));
            break;
        case 18: {
            label = "HUD style";
            // The name table lives in hudStyleName() beside the count constant.
            const int style = g_hudStyle.load(std::memory_order_relaxed);
            const char* styleName = hudStyleName(style);
            std::snprintf(value, sizeof(value), "%s",
                          styleName != nullptr ? styleName : "-");
            break;
        }
        case 19:
            label = "Reset defaults";
            std::snprintf(value, sizeof(value), "Enter");
            break;
        case 20:
            label = "Launch control";
            std::snprintf(
                value, sizeof(value), "%s",
                g_launchEnabled.load(std::memory_order_relaxed) ? "On" : "Off");
            break;
        case 21:
            label = "Launch RPM";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_launchRpm.load(std::memory_order_relaxed));
            break;
        case 33: {
            label = "Launch grip";
            char gripText[16] = {};
            // 1.00 writes nothing, so name the value instead of a number the
            // player would have to decode.
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::runGripLabel(
                              g_launchGrip.load(std::memory_order_relaxed),
                              gripText, sizeof(gripText)));
            break;
        }
        case 22: {
            label = "Speed unit";
            const int unit = g_speedUnit.load(std::memory_order_relaxed);
            std::snprintf(value, sizeof(value), "%s",
                          unit == 1 ? "KM/H" : (unit == 2 ? "MPH" : "Auto"));
            break;
        }
        case 23:
            label = "Brake strength";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_brakeStrength.load(std::memory_order_relaxed));
            break;
        case 24:
            label = "Brake bias";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_brakeBias.load(std::memory_order_relaxed));
            break;
        case 46:
            label = "Timing log";
            std::snprintf(value, sizeof(value), "%s",
                          g_timingLog.load(std::memory_order_relaxed) ? "On"
                                                                      : "Off");
            break;
        case 45:
            label = "Brake boost";
            std::snprintf(value, sizeof(value), "%s",
                          g_brakeBoost.load(std::memory_order_relaxed) ? "On"
                                                                       : "Off");
            break;
        case 44:
            label = "TC slip trigger";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_tcSlipTrigger.load(std::memory_order_relaxed));
            break;
        case 34:
            label = "Best 0-100";
            if (g_runLog.has100)
                std::snprintf(value, sizeof(value), "%.2f s",
                              g_runLog.best100.timeTo100Kph);
            else
                std::snprintf(value, sizeof(value), "--");
            break;
        case 35:
        case 38: {
            const bool has =
                item == 35 ? g_runLog.has100 : g_runLog.has100to200;
            const drivingoverhaul::RunRecord& best =
                item == 35 ? g_runLog.best100 : g_runLog.best100to200;
            label = "  grip / RPM";
            char gripText[16] = {};
            if (has)
                std::snprintf(value, sizeof(value), "%s / %.2f",
                              drivingoverhaul::runGripLabel(best.grip, gripText,
                                                            sizeof(gripText)),
                              best.launchRpm);
            else
                std::snprintf(value, sizeof(value), "--");
            break;
        }
        case 36:
        case 39: {
            const bool has =
                item == 36 ? g_runLog.has100 : g_runLog.has100to200;
            const drivingoverhaul::RunRecord& best =
                item == 36 ? g_runLog.best100 : g_runLog.best100to200;
            label = "  mode / TC";
            if (has)
                std::snprintf(
                    value, sizeof(value), "%s / %s",
                    driveModeName(best.driveMode),
                    drivingoverhaul::assistModeName(
                        drivingoverhaul::assistModeFromInt(best.tcMode)));
            else
                std::snprintf(value, sizeof(value), "--");
            break;
        }
        case 37:
            label = "Best 100-200";
            if (g_runLog.has100to200)
                std::snprintf(value, sizeof(value), "%.2f s",
                              g_runLog.best100to200.time100To200);
            else
                std::snprintf(value, sizeof(value), "--");
            break;
        case 40:
            label = "Runs";
            std::snprintf(value, sizeof(value), "%d", g_runLog.count);
            break;
        case 42:
            label = "Best 100-0";
            if (g_runLog.hasBrake) {
                // The stop that won may have started above 100, so the tab
                // prints the equivalent distance from 100 rather than its own.
                std::snprintf(
                    value, sizeof(value), "%.1f m",
                    drivingoverhaul::brakeDistanceFrom100(g_runLog.bestBrake));
            } else
                std::snprintf(value, sizeof(value), "--");
            break;
        case 43:
            label = "  strength / bias";
            if (g_runLog.hasBrake)
                std::snprintf(value, sizeof(value), "%.2f / %+.2f",
                              g_runLog.bestBrake.strength,
                              g_runLog.bestBrake.bias);
            else
                std::snprintf(value, sizeof(value), "--");
            break;
        case 41:
            label = "Clear runs";
            std::snprintf(value, sizeof(value), "Enter");
            break;
        case 31:
            label = "Dial size";
            std::snprintf(value, sizeof(value), "%.2f",
                          g_twinScale.load(std::memory_order_relaxed));
            break;
        case 32: {
            label = "Dial corner";
            const int corner = g_twinCorner.load(std::memory_order_relaxed);
            std::snprintf(value, sizeof(value), "%s",
                          corner == 1
                              ? "Bottom left"
                              : (corner == 2 ? "Top right"
                                             : (corner == 3 ? "Top left"
                                                            : "Bottom right")));
            break;
        }
        case 47:
            label = "Bonnet camera key";
            if (binding == 47)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_hoodCamKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 48:
            label = "Seat camera key";
            if (binding == 48)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_seatCamKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 49:
            label = "Interior camera key";
            if (binding == 49)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_interiorCamKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 53: {
            static const char* const kNames[] = {"Close", "Normal", "Far", "Long"};
            const int mode = g_followDistance.load(std::memory_order_relaxed);
            std::snprintf(value, sizeof(value), "%s",
                          mode >= 0 && mode < kFollowDistanceCount ? kNames[mode]
                                                                   : "Normal");
            label = "Follow distance";
            break;
        }
        case 52: {
            // Nothing to show beside the row but what it will do.
            const std::uint32_t model =
                g_telemetryModel.load(std::memory_order_relaxed);
            std::snprintf(value, sizeof(value), model != 0 ? "clear" : "-");
            label = "Reset this car's cameras";
            break;
        }
        case 51:
            label = "Follow camera key";
            if (binding == 51)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_followCamKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 50:
            label = "First-person view key";
            if (binding == 50)
                std::snprintf(value, sizeof(value), "Press...");
            else
                std::snprintf(value, sizeof(value), "%s",
                              keyLabel(g_viewModeKey.load(std::memory_order_relaxed),
                                       labelBuffer, sizeof(labelBuffer)));
            break;
        case 25:
            label = "Lock TC/SC pad";
            std::snprintf(value, sizeof(value), "%s",
                          g_lockAssistButtons.load(std::memory_order_relaxed)
                              ? "On"
                              : "Off");
            break;
        case 26:
            label = "Mode pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_modeButton.load(std::memory_order_relaxed)));
            break;
        case 27:
            label = "TC pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_tcButton.load(std::memory_order_relaxed)));
            break;
        case 28:
            label = "SC pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_scButton.load(std::memory_order_relaxed)));
            break;
        case 29:
            label = "Upshift pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_upshiftPad.load(std::memory_order_relaxed)));
            break;
        case 30:
            label = "Downshift pad";
            std::snprintf(value, sizeof(value), "%s",
                          drivingoverhaul::padButtonName(
                              g_downshiftPad.load(std::memory_order_relaxed)));
            break;
        default:
            break;
        }

        if (item < 0)
            continue;
        const uint32_t labelColour = i == selected ? 0xFFFFFFFF : 0xC3CBD6FF;
        drawText(label, x + 0.020f, lineY, 0.016f, labelColour, 0);
        drawText(value, x + w - 0.020f, lineY, 0.016f, 0xE8C56AFF, 2);
    }

    drawRect(x + 0.014f, y + h - 0.034f, w - 0.028f, 0.001f, 0x2B2E33FF);
    // On foot the pad can close the menu but not edit it, so say that instead of
    // advertising keys that do nothing.
    if (g_inVehicle.load(std::memory_order_relaxed))
        drawText("Up/Dn select  L/R value  A enter  B+L/R tab  B+A close",
                 x + 0.014f, y + h - 0.024f, 0.011f, 0x7A8494FF, 0);
    else
        drawText("In a car to change settings  keyboard works  B+A close",
                 x + 0.014f, y + h - 0.024f, 0.011f, 0x7A8494FF, 0);
    // Long tabs scroll instead of growing past the panel; the counter is the
    // only cue that there are more lines in the direction you are not seeing.
    // It counts rows, not lines, because a title is not something the player can
    // be "on": 4/13 rather than 5/15.
    if (count > kMenuVisibleRows) {
        int ordinal = 0;
        int rows = 0;
        for (int i = 0; i < count; ++i) {
            if (!isSettingRow(pageItemAt(page, i)))
                continue;
            ++rows;
            if (i <= selected)
                ordinal = rows;
        }
        char counter[16];
        std::snprintf(counter, sizeof(counter), "%d/%d", ordinal, rows);
        drawText(counter, x + w - 0.014f, y + h - 0.024f, 0.011f, 0x7A8494FF,
                 2);
    }

    // Tooltip for the selected row. It sits under the panel instead of inside
    // it: two lines of explanation never fit between the last row and the key
    // hint, and growing the panel would push the rows off the same footprint.
    {
        char lines[3][drivingoverhaul::kMenuHelpMaxChars];
        const int lineCount = drivingoverhaul::wrapHelp(
            drivingoverhaul::menuItemHelp(currentMenuItem()), lines, 3, 58);
        if (lineCount > 0) {
            const float tipX = x;
            const float tipY = y + h + 0.006f;
            const float tipH = 0.012f + static_cast<float>(lineCount) * 0.017f;
            drawRect(tipX - 0.003f, tipY - 0.003f, w + 0.006f, tipH + 0.006f,
                     0x00000090);
            drawRect(tipX, tipY, w, tipH, 0x14181EEE);
            drawRect(tipX, tipY, 0.002f, tipH, 0xE8C56AFF);
            for (int line = 0; line < lineCount; ++line)
                drawText(lines[line], tipX + 0.010f,
                         tipY + 0.006f + static_cast<float>(line) * 0.017f,
                         0.009f, 0xAFC0D6FF, 0);
        }
    }
}

// Steps a pad binding one button forward or back, wrapping at both ends, so
// left and right are not the same press.
int stepPadButton(int current, int direction) {
    const int count = drivingoverhaul::kPadButtonCount;
    return (current + (direction >= 0 ? 1 : count - 1)) % count;
}

void adjustMenuItem(int item, int direction) {
    switch (item) {
    case 53: {
        const int mode = g_followDistance.load(std::memory_order_relaxed);
        int next = mode + (direction > 0 ? 1 : -1);
        if (next < 0)
            next = kFollowDistanceCount - 1;
        if (next >= kFollowDistanceCount)
            next = 0;
        g_followDistance.store(next, std::memory_order_relaxed);
        g_configDirty.store(true, std::memory_order_relaxed);
        return;
    }
    case 0:
        cycleMode(direction);
        break;
    case 1: {
        const float maxRpm = g_maxRpm.load();
        g_minRpm.store(clampValue(g_minRpm.load() + direction * 0.01f, 0.10f,
                                  maxRpm - 0.05f));
        g_configDirty.store(true);
        break;
    }
    case 2: {
        const float minRpm = g_minRpm.load();
        g_maxRpm.store(clampValue(g_maxRpm.load() + direction * 0.01f,
                                  minRpm + 0.05f, 0.95f));
        g_configDirty.store(true);
        break;
    }
    case 3:
        g_throttleFloor.store(clampValue(
            g_throttleFloor.load() + direction * 0.01f, 0.0f, 0.50f));
        g_configDirty.store(true);
        break;
    case 4:
        g_holdFirstGear.store(!g_holdFirstGear.load());
        g_configDirty.store(true);
        break;
    case 5:
    case 6:
        break;
    case 7:
        // The same call the F9 hotkey makes, so the row and the key both raise
        // the HUD's own on-screen notice.
        toggleHud();
        break;
    case 8:
        cycleTcMode(direction);
        break;
    case 9:
        cycleScMode(direction);
        break;
    case 11:
        break;
    case 12:
        toggleTelemetryLog();
        break;
    case 13:
        g_devMode.store(!g_devMode.load());
        g_configDirty.store(true);
        break;
    case 14:
        g_tcCutNormal.store(
            clampValue(g_tcCutNormal.load() + direction * 0.01f, 0.05f, 0.90f));
        g_configDirty.store(true);
        break;
    case 15:
        g_tcCutSport.store(
            clampValue(g_tcCutSport.load() + direction * 0.01f, 0.05f, 0.90f));
        g_configDirty.store(true);
        break;
    case 16:
        g_scSlipNormal.store(
            clampValue(g_scSlipNormal.load() + direction * 0.5f, 2.0f, 20.0f));
        g_configDirty.store(true);
        break;
    case 17:
        g_scSlipSport.store(
            clampValue(g_scSlipSport.load() + direction * 0.5f, 2.0f, 20.0f));
        g_configDirty.store(true);
        break;
    case 18:
        g_hudStyle.store(
            nextHudStyle(g_hudStyle.load(), direction < 0 ? -1 : 1));
        g_configDirty.store(true);
        break;
    case 19:
        // Reset defaults is an action, not a value: left/right must not wipe
        // every setting, so only Enter and the pad's A reach resetConfig().
        break;
    case 20:
        g_launchEnabled.store(!g_launchEnabled.load());
        g_configDirty.store(true);
        break;
    case 21:
        g_launchRpm.store(
            clampValue(g_launchRpm.load() + direction * 0.01f, 0.20f, 0.90f));
        g_configDirty.store(true);
        break;
    case 33:
        g_launchGrip.store(
            clampValue(g_launchGrip.load() + direction * 0.05f, 0.10f, 1.00f));
        g_configDirty.store(true);
        break;
    case 46:
        g_timingLog.store(!g_timingLog.load());
        g_configDirty.store(true);
        break;
    case 45:
        g_brakeBoost.store(!g_brakeBoost.load());
        g_configDirty.store(true);
        break;
    case 44:
        g_tcSlipTrigger.store(clampValue(
            g_tcSlipTrigger.load() + direction * 0.01f, 0.05f, 0.50f));
        g_configDirty.store(true);
        break;
    case 22:
        // Left steps back through Auto, KM/H, MPH instead of stepping forward
        // whichever way the player pressed.
        g_speedUnit.store((g_speedUnit.load() + (direction >= 0 ? 1 : 2)) % 3);
        g_configDirty.store(true);
        break;
    case 23:
        g_brakeStrength.store(clampValue(
            g_brakeStrength.load() + direction * 0.05f, 0.50f, 3.00f));
        g_configDirty.store(true);
        break;
    case 24:
        g_brakeBias.store(
            clampValue(g_brakeBias.load() + direction * 0.05f, -1.00f, 1.00f));
        g_configDirty.store(true);
        break;
    case 25:
        g_lockAssistButtons.store(!g_lockAssistButtons.load());
        g_configDirty.store(true);
        break;
    case 31:
        g_twinScale.store(
            clampValue(g_twinScale.load() + direction * 0.05f, 0.50f, 1.50f));
        g_configDirty.store(true);
        break;
    case 32:
        g_twinCorner.store((g_twinCorner.load() + (direction >= 0 ? 1 : 3)) %
                           4);
        g_configDirty.store(true);
        break;
    case 26:
        g_modeButton.store(stepPadButton(g_modeButton.load(), direction));
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 27:
        g_tcButton.store(stepPadButton(g_tcButton.load(), direction));
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 28:
        g_scButton.store(stepPadButton(g_scButton.load(), direction));
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 29:
        g_upshiftPad.store(stepPadButton(g_upshiftPad.load(), direction));
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    case 30:
        g_downshiftPad.store(stepPadButton(g_downshiftPad.load(), direction));
        g_configDirty.store(true);
        resolvePadBindingAtomics();
        break;
    default:
        break;
    }
}

void activateMenuItem(int item, bool fromPad) {
    if (item < 0)
        return;
    switch (item) {
    // Rows that bind a key: Enter arms the binding and the next key press is
    // the value. A pad cannot name a key, so say so instead of leaving the row
    // on "Press..." until the player guesses.
    case 5:
    case 6:
    case 11:
    case 47:
    case 48:
    case 49:
    case 51:
    case 50:
        g_bindingItem.store(item, std::memory_order_relaxed);
        if (fromPad)
            notify("Driving Overhaul: press the key on the keyboard to bind");
        return;
    case 7:
        toggleHud();
        return;
    case 12:
        toggleTelemetryLog();
        return;
    case 19:
        resetConfig();
        return;
    case 52: {
        // A placement that went wrong must be recoverable without quitting the
        // game and editing the ini by hand: this drops the current car's four
        // placements and nothing else.
        const std::uint32_t model =
            g_telemetryModel.load(std::memory_order_relaxed);
        if (model == 0) {
            notify("Driving Overhaul: no car to reset");
            return;
        }
        bool cleared = false;
        for (int kind = 0; kind < kCameraKindCount; ++kind) {
            cleared |= clearCameraOffsets(g_cameraBook, model,
                                          static_cast<CameraKind>(kind));
        }
        if (cleared) {
            g_configDirty.store(true, std::memory_order_relaxed);
            char message[128];
            std::snprintf(message, sizeof(message),
                          "Driving Overhaul: cameras reset for model 0x%08X",
                          model);
            logLine(message);
            notify("Driving Overhaul: cameras reset for this car");
        } else {
            notify("Driving Overhaul: this car had no placements saved");
        }
        return;
    }
    case 41:
        drivingoverhaul::clearRunLog(g_runLog);
        notify("Driving Overhaul: run log cleared");
        return;
    // The Log tab's readouts have nothing to activate.
    case 34:
    case 35:
    case 36:
    case 37:
    case 38:
    case 39:
    case 40:
    case 42:
    case 43:
        return;
    default:
        break;
    }
    // Everything else is a value, so Enter and the pad's A do what right does.
    // This used to be a hand-written list of ids, which silently left the rows
    // added later (dial size, dial corner, launch grip, TC slip trigger, brake
    // boost, timing log, the pad lock) doing nothing on Enter.
    adjustMenuItem(item, 1);
}

}  // namespace drivingoverhaul
