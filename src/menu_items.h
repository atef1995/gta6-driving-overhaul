#pragma once

// The settings menu's shape: one stable id per row, the rows grouped into tabs
// and into titled sections inside each tab, and the tab names. Pure data with no
// game includes, so the table can be tested - menu_help_tests walks it to prove
// every row has a tooltip, no row is listed twice (the Display tab used to carry
// a second "Hood camera key" row editing the same value as Controls), and every
// title has a row under it.

#include "menu_help.h"

namespace drivingoverhaul {

// Stable ids. Never renumber one: the binding state, the tooltips and the
// hand-written INI comments all key off these numbers. A retired row keeps its
// number reserved instead of being handed to a new setting.
enum MenuItem {
    kItemDriveMode = 0,
    kItemMinRpm = 1,
    kItemMaxRpm = 2,
    kItemThrottleFloor = 3,
    kItemHoldFirstGear = 4,
    kItemUpshiftKey = 5,
    kItemDownshiftKey = 6,
    kItemShowHud = 7,
    kItemTractionControl = 8,
    kItemStabilityControl = 9,
    // 10 was a duplicate "Hood camera key" row on Display, editing the same
    // value as kItemBonnetCamKey. Retired, not reused.
    kItemHudKey = 11,
    kItemTelemetryLog = 12,
    kItemDevMode = 13,
    kItemTcCutNormal = 14,
    kItemTcCutSport = 15,
    kItemScSlipNormal = 16,
    kItemScSlipSport = 17,
    kItemHudStyle = 18,
    kItemResetDefaults = 19,
    kItemLaunchControl = 20,
    kItemLaunchRpm = 21,
    kItemSpeedUnit = 22,
    kItemBrakeStrength = 23,
    kItemBrakeBias = 24,
    kItemLockAssistButtons = 25,
    kItemModePad = 26,
    kItemTcPad = 27,
    kItemScPad = 28,
    kItemUpshiftPad = 29,
    kItemDownshiftPad = 30,
    kItemDialSize = 31,
    kItemDialCorner = 32,
    kItemLaunchGrip = 33,
    // The Log tab's readouts, in the order it prints them.
    kItemBest100 = 34,
    kItemBest100Grip = 35,
    kItemBest100Mode = 36,
    kItemBest100to200 = 37,
    kItemBest100to200Grip = 38,
    kItemBest100to200Mode = 39,
    kItemRunCount = 40,
    kItemClearRuns = 41,
    kItemBestBrake = 42,
    kItemBestBrakeSetup = 43,
    kItemTcSlipTrigger = 44,
    kItemBrakeBoost = 45,
    kItemTimingLog = 46,
    kItemBonnetCamKey = 47,
    kItemSeatCamKey = 48,
    kItemInteriorCamKey = 49,
    kItemViewModeKey = 50,
    kItemFollowCamKey = 51,
    kItemForgetCameras = 52,
    kItemFollowDistance = 53,
    kItemCount = 54
};

// Tabs, in the order the header draws them: what the car does, what the assists
// do to it, the brakes, what is on screen, what the hands press, the install
// itself, and the session's timed runs.
enum MenuPage {
    kPageDrive = 0,
    kPageAssists = 1,
    kPageBrakes = 2,
    kPageDisplay = 3,
    kPageControls = 4,
    kPageSystem = 5,
    kPageLog = 6,
    kPageCount = 7
};

// Section titles, in the order they are printed. A title is a line of its own
// inside a tab and is never selectable, so the d-pad steps over it.
enum SectionTitle {
    kSectionMode = 0,
    kSectionShiftPoints = 1,
    kSectionTraction = 2,
    kSectionStability = 3,
    kSectionLaunch = 4,
    kSectionPedal = 5,
    kSectionBrakeAssist = 6,
    kSectionHud = 7,
    kSectionDial = 8,
    kSectionKeyboard = 9,
    kSectionGamepad = 10,
    kSectionLogging = 11,
    kSectionDeveloper = 12,
    kSectionReset = 13,
    kSectionAcceleration = 14,
    kSectionBraking = 15,
    kSectionSession = 16,
    kSectionCount = 17
};

inline constexpr const char* kSectionTitles[kSectionCount] = {
    "MODE",      "SHIFT POINTS", "TRACTION CONTROL", "STABILITY CONTROL",
    "LAUNCH",    "PEDAL",        "ASSIST",           "HUD",
    "DIAL",      "KEYBOARD",     "GAMEPAD",          "LOGGING",
    "DEVELOPER", "RESET",        "ACCELERATION",     "BRAKING",
    "SESSION"};

// A tab with more lines than this scrolls; the window code is what keeps a
// growing tab inside the panel instead of growing it.
inline constexpr int kMenuVisibleRows = 8;

// How a line is encoded:
//   id >= 0   a setting row (a MenuItem)
//   <= -10    a section title, its index is (-10 - value) into kSectionTitles
// The title encoding starts well clear of a setting id, so a row is always a
// row and a title can never be mistaken for one.
inline constexpr int kSectionFirst = -10;

constexpr int sectionHeader(SectionTitle title) {
    return kSectionFirst - static_cast<int>(title);
}

constexpr bool isSettingRow(int line) {
    return line >= 0;
}

constexpr bool isSectionHeader(int line) {
    return line <= kSectionFirst;
}

inline constexpr const char* sectionTitleText(int line) {
    const int index = kSectionFirst - line;
    return index >= 0 && index < kSectionCount ? kSectionTitles[index] : "";
}

// One tab: its lines in drawing order and how many of them there are. No padding
// to skip, so a tab can hold exactly what it shows.
struct MenuPageLayout {
    const int* lines = nullptr;
    int count = 0;
};

template <int N> constexpr MenuPageLayout pageLayout(const int (&lines)[N]) {
    return MenuPageLayout{lines, N};
}

// Drive: how the car is driven, then where it shifts.
inline constexpr int kDriveLines[] = {sectionHeader(kSectionMode),
                                      kItemDriveMode,
                                      sectionHeader(kSectionShiftPoints),
                                      kItemMinRpm,
                                      kItemMaxRpm,
                                      kItemThrottleFloor,
                                      kItemHoldFirstGear};

// Assists: each assist with its own tuning, then launch control.
inline constexpr int kAssistLines[] = {sectionHeader(kSectionTraction),
                                       kItemTractionControl,
                                       kItemTcSlipTrigger,
                                       kItemTcCutNormal,
                                       kItemTcCutSport,
                                       sectionHeader(kSectionStability),
                                       kItemStabilityControl,
                                       kItemScSlipNormal,
                                       kItemScSlipSport,
                                       sectionHeader(kSectionLaunch),
                                       kItemLaunchControl,
                                       kItemLaunchRpm,
                                       kItemLaunchGrip};

// Brakes: the pedal itself, then the assist on top of it.
inline constexpr int kBrakeLines[] = {
    sectionHeader(kSectionPedal), kItemBrakeStrength, kItemBrakeBias,
    sectionHeader(kSectionBrakeAssist), kItemBrakeBoost};

// Display: what the HUD draws, then the picture dial's geometry.
inline constexpr int kDisplayLines[] = {
    sectionHeader(kSectionHud),  kItemShowHud,  kItemHudStyle,  kItemSpeedUnit,
    sectionHeader(kSectionDial), kItemDialSize, kItemDialCorner};

// Controls: every key first, then every pad button. The camera keys live here
// only - they used to be listed a second time on Display.
inline constexpr int kControlLines[] = {sectionHeader(kSectionKeyboard),
                                        kItemUpshiftKey,
                                        kItemDownshiftKey,
                                        kItemHudKey,
                                        kItemBonnetCamKey,
                                        kItemSeatCamKey,
                                        kItemInteriorCamKey,
                                        kItemFollowCamKey,
                                        kItemFollowDistance,
                                        kItemViewModeKey,
                                        sectionHeader(kSectionGamepad),
                                        kItemModePad,
                                        kItemTcPad,
                                        kItemScPad,
                                        kItemUpshiftPad,
                                        kItemDownshiftPad,
                                        kItemLockAssistButtons};

// System: logging, the dev overlay and the way back to defaults.
inline constexpr int kSystemLines[] = {sectionHeader(kSectionLogging),
                                       kItemTelemetryLog,
                                       kItemTimingLog,
                                       sectionHeader(kSectionDeveloper),
                                       kItemDevMode,
                                       sectionHeader(kSectionReset),
                                       kItemForgetCameras,
                                       kItemResetDefaults};

// Log: this session's timed runs, read-only apart from Clear runs.
inline constexpr int kLogLines[] = {sectionHeader(kSectionAcceleration),
                                    kItemBest100,
                                    kItemBest100Grip,
                                    kItemBest100Mode,
                                    kItemBest100to200,
                                    kItemBest100to200Grip,
                                    kItemBest100to200Mode,
                                    sectionHeader(kSectionBraking),
                                    kItemBestBrake,
                                    kItemBestBrakeSetup,
                                    sectionHeader(kSectionSession),
                                    kItemRunCount,
                                    kItemClearRuns};

// Every id must have a tooltip in menu_help.h and must appear on exactly one
// tab; menu_help_tests enforces both, plus that a tab opens with a title, never
// ends on one, and never has two titles in a row.
inline constexpr MenuPageLayout kPageLayouts[kPageCount] = {
    pageLayout(kDriveLines),   pageLayout(kAssistLines),
    pageLayout(kBrakeLines),   pageLayout(kDisplayLines),
    pageLayout(kControlLines), pageLayout(kSystemLines),
    pageLayout(kLogLines)};

inline constexpr const char* kPageNames[kPageCount] = {
    "Drive", "Assists", "Brakes", "Display", "Controls", "System", "Log"};

// A row id past the help table would draw a blank tooltip, so the two tables
// are tied together here instead of at runtime.
static_assert(kItemCount <= kMenuHelpCount,
              "a menu row id has no room in the help table");

}  // namespace drivingoverhaul
