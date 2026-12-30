#include "menu_help.h"
#include "menu_items.h"

#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

int main() {
    using drivingoverhaul::isSectionHeader;
    using drivingoverhaul::isSettingRow;
    using drivingoverhaul::kItemCount;
    using drivingoverhaul::kMenuHelpCount;
    using drivingoverhaul::kMenuHelpMaxChars;
    using drivingoverhaul::kPageCount;
    using drivingoverhaul::kPageLayouts;
    using drivingoverhaul::kPageNames;
    using drivingoverhaul::kSectionCount;
    using drivingoverhaul::menuItemHelp;
    using drivingoverhaul::sectionTitleText;
    using drivingoverhaul::wrapHelp;

    // The menu tables are the only list of rows, so walk them: every row needs a
    // tooltip, no row may sit on two tabs (Display used to carry a second "Hood
    // camera key" row editing the same value as Controls), every setting must be
    // reachable - a row dropped from a table is a setting the player can no
    // longer change - and a tag must group rows instead of hanging over nothing.
    {
        bool seen[kItemCount] = {};
        int rows = 0;
        for (int page = 0; page < kPageCount; ++page) {
            CHECK(kPageNames[page] != nullptr && kPageNames[page][0] != '\0');
            const int count = kPageLayouts[page].count;
            // A tab with no lines would draw an empty panel and swallow the
            // selection keys.
            CHECK(kPageLayouts[page].lines != nullptr && count > 0);

            bool previousWasTitle = false;
            for (int i = 0; i < count; ++i) {
                const int line = kPageLayouts[page].lines[i];
                // A title opens its section: never two in a row, never one at
                // the bottom of the tab with no rows under it.
                if (isSectionHeader(line)) {
                    CHECK(!previousWasTitle);
                    CHECK(i + 1 < count);
                    CHECK(std::strlen(sectionTitleText(line)) > 0);
                    previousWasTitle = true;
                    continue;
                }
                previousWasTitle = false;
                ++rows;
                CHECK(isSettingRow(line));
                if (!isSettingRow(line))
                    continue;
                CHECK(line < kItemCount);
                CHECK(line < kMenuHelpCount);
                if (line >= kItemCount)
                    continue;
                CHECK(!seen[line]);
                seen[line] = true;
                CHECK(std::strlen(menuItemHelp(line)) > 10);
            }
            // A title that trails the tab, or a tab of titles only, is a table
            // that lost a row.
            CHECK(!previousWasTitle);
        }
        // Id 10 is retired (the duplicate bonnet-camera row); every other id is
        // on exactly one tab.
        for (int item = 0; item < kItemCount; ++item)
            CHECK(item == 10 ? !seen[item] : seen[item]);
        CHECK(rows == kItemCount - 1);
        // Every title names something, and none is unreachable.
        for (int title = 0; title < kSectionCount; ++title)
            CHECK(std::strlen(sectionTitleText(-10 - title)) > 0);
        CHECK(std::strcmp(sectionTitleText(-10 - kSectionCount), "") == 0);
    }

    CHECK(std::strlen(menuItemHelp(-1)) == 0);
    CHECK(std::strlen(menuItemHelp(99)) == 0);

    char lines[4][kMenuHelpMaxChars];

    // Wrapping keeps every line inside the width and does not lose words.
    {
        const int n = wrapHelp(
            "Normal is stock. Sport holds upshifts to a throttle-scaled RPM "
            "target.",
            lines, 4, 40);
        CHECK(n >= 2);
        for (int i = 0; i < n; ++i)
            CHECK(std::strlen(lines[i]) <= 40);

        std::string joined;
        for (int i = 0; i < n; ++i) {
            joined += lines[i];
            joined += ' ';
        }
        CHECK(joined.find("throttle-scaled") != std::string::npos);
        CHECK(joined.find("target.") != std::string::npos);
        CHECK(joined.find("  ") == std::string::npos);
    }

    // The line count is capped, and text past the cap is dropped rather than
    // overflowing the tooltip.
    {
        const int capped = wrapHelp(
            "one two three four five six seven eight nine ten", lines, 2, 12);
        CHECK(capped == 2);
        for (int i = 0; i < capped; ++i)
            CHECK(std::strlen(lines[i]) <= 12);
    }

    // A single short string is one line.
    {
        CHECK(wrapHelp("Short", lines, 3, 20) == 1);
        CHECK(std::strcmp(lines[0], "Short") == 0);
    }

    // A word wider than the whole line is hard-broken, not dropped.
    {
        const int hard =
            wrapHelp("Supercalifragilisticexpialidocious", lines, 3, 10);
        CHECK(hard == 3);
        CHECK(std::strlen(lines[0]) == 10);
    }

    // Nothing to draw for empty text.
    CHECK(wrapHelp("", lines, 3, 20) == 0);

    return failures == 0 ? 0 : 1;
}
