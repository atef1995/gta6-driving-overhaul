#include "menu_help.h"

#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;

#define CHECK(expr)                                                        \
    do {                                                                   \
        if (!(expr)) {                                                     \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

int main() {
    using drivingoverhaul::kMenuHelpCount;
    using drivingoverhaul::kMenuHelpMaxChars;
    using drivingoverhaul::menuItemHelp;
    using drivingoverhaul::wrapHelp;

    // Every row the F11 menu can show must have a tooltip. Item 25 is the gap in
    // the id space (the page tables skip it); everything else has text.
    for (int i = 0; i < kMenuHelpCount; ++i) {
        if (i == 25) {
            CHECK(std::strlen(menuItemHelp(i)) == 0);
            continue;
        }
        CHECK(std::strlen(menuItemHelp(i)) > 10);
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
        const int capped =
            wrapHelp("one two three four five six seven eight nine ten", lines, 2,
                     12);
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
