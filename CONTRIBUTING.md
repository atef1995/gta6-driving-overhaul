# Contributing

Short version: small changes, one feature at a time, with a real drive behind them and the
commands below run locally. There is no continuous integration on this repository, so nothing is
checked until you run it.

## Reporting a bug

Use the bug form (Issues → New issue). It asks for the one thing that cannot be guessed: the
`Driving Overhaul:` lines out of `ViceHook.log`, plus the twenty lines before them.

- The log sits beside `ViceHook.dll`, in the same folder as `DrivingOverhaul.asi`.
- The plugin only works on game build `1.0.2.1` (PE timestamp `1794606036`). Say which install you
  play: Vodka, the larp runner, or another one.
- If the problem is the overlay, say which style and whether it happens with the plain Bar style
  too.
- If the problem is the assists or the camera, say what you were driving, roughly how fast, and
  which drive mode and traction mode were on.

Feature requests use the other form. Anything about a different game build belongs in neither:
those offsets need fresh reverse engineering, not a patch.

## Building

Windows, Visual Studio 2022 with the x64 C++ workload, CMake 3.21 or newer. The shell used here is
git-bash, so native paths are written `C:/...`.

Two vendor folders are partly left out of the repository and have to be restored, or nothing links:

```bash
git clone --depth 1 --branch v0.38.0 https://github.com/0x000NULL/vicehook.git "$TMPDIR/vicehook-src"
cp -r "$TMPDIR/vicehook-src/template/SDK/inc" "$TMPDIR/vicehook-src/template/SDK/lib" ./SDK
git clone --depth 1 --branch v1.3.4 https://github.com/TsudaKageyu/minhook.git vendor/minhook
```

Then:

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The last command must end `100% tests passed, 0 tests failed out of 18`. The plugin is
`build/Release/DrivingOverhaul.asi`.

## What a change has to come with

- **One feature per pull request.** Two unrelated fixes in one branch cannot be reviewed or
  reverted separately.
- **A test for anything that is pure rules.** Everything in `src/*.h` except the two files that
  talk to the loader is plain C++ that runs without the game: `policy.h`, `assists.h`,
  `brakes.h`, `launch_control.h`, `pad_buttons.h`, `slip_ratio.h`, `telemetry.h`, `hood_camera.h`,
  `hud_dial.h`, `menu_help.h`, `update.h`. Each has `tests/<name>_test.cpp` and a target in
  `CMakeLists.txt`; copy the nearest one. Write the check first, watch it fail, then make it pass.
- **A drive, described.** Say what you drove, which vehicle, roughly which speed, and the frame
  rate if the fault only shows up at a low one. `ctest` passing says nothing about the game.
- **Log lines, not adjectives.** If your change fixes something that goes wrong in game, it should
  leave a line in `ViceHook.log` that says so, once, when it happens.
- **No edits under `SDK/` or `vendor/`.** They are copies of upstream releases; a change there
  belongs in the upstream project and in a version bump here.
- **Formatting.** `clang-format --dry-run --Werror src/*.cpp src/*.h tests/*.cpp` must print
  nothing. The style is in `.clang-format`: four spaces, 80 columns, braces attached, includes
  never reordered.
- **Line endings.** Source files are CRLF. A file rewritten as LF shows up as a whole-file change.
- **Nothing from `build/`, `dist/`, `.vs/`, `.idea/` or `.hermes/`.** They are ignored, keep it
  that way.

## How the code is arranged

- `src/plugin.cpp` is the shell: settings, the menu, the overlay, the traffic with the loader,
  and the script loop that runs once per frame.
- The game is only called from that loop. The MinHook detour and the key handler read and write
  plain fields; a game call from either of them returns zeros and prints
  `called outside a script fiber: refused`.
- Menu rows are item ids in the per-tab line arrays in `src/menu_items.h`; the title above a group
  is a `sectionHeader(kSectionX)` line, drawn but never selectable. Adding, moving or renaming a
  row means changing the line array, the label switch, `adjustMenuItem`, `activateMenuItem` and
  `menuItemHelp` together, or `menu_help_tests` fails.
- Settings are rows in `kSettingsTable` in `src/config.cpp`. One row is enough to make a setting
  load, save, reset and clamp.

## Two rules that bite

- The build is `/W4 /WX`: one unused variable fails the whole build.
- `DrivingOverhaul.ini` is rewritten from memory every time the plugin unloads, including on
  `Insert`. A hand edit made while the game is up is lost; change values in the menu.

## Commits and licence

Subject in the imperative, short, and the body says what was measured or fixed. This project is
GPL-3.0: by sending a patch you agree it ships under that licence, and it is not re-licensed for
another one.
