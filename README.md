# SportShifts

A GTA VI `.asi` plugin for ViceHook that stops the automatic gearbox upshifting
too early at part throttle, with an F12 Normal/Sport toggle.

Normal leaves the game's gearbox alone. Sport holds an upshift until a
throttle-scaled RPM target is reached:

```
target = 0.32 + (0.85 - 0.32) * throttle
```

At 80% throttle that is about 74% of the tachometer. Coasting, reverse,
downshifts and full throttle keep stock behaviour.

## Requirements

- GTA VI Xbox Series build `1.0.2.1` (`game_scarlett_master.exe`, PE timestamp
  `1794606036`) running under a VIctory-family layer (VIctory, larp, VODKA,
  darner).
- ViceHook 0.10.0 or newer.
- An analog controller. The plugin identifies the player's gearbox by matching
  the gearbox update's throttle to the pad's right trigger. A keyboard-only
  player has no analog trigger, so Sport may never engage.
- Offline single-player only.

## Install

Copy `SportShifts.asi` next to `ViceHook.dll` in the layer's mods folder. For
VODKA that is the `mods` folder beside `vodka.exe` (or `%LARP_MODS_DIR%` when
set).

Start the game. Press **F12** to cycle Normal -> Sport -> Manual.
- **Normal** leaves the gearbox stock.
- **Sport** holds automatic upshifts to the throttle-scaled RPM target.
- **Manual** holds the selected gear; the upshift and downshift buttons are
  configurable (PageUp/PageDown by default). The game's own clutch and shift
  timing still work. A downshift that would go past 115% of the redline is
  refused (a notification shows).

Press **F11** for the settings menu:

- Up/Down selects a row.
- Left/Right changes the value.
- Enter toggles Sport mode, Hold first gear, Show HUD, runs Reset defaults, or
  starts binding the selected shift button.
- While binding, press the key or controller button you want; Escape cancels.
- Backspace or F11 closes.

Press **\\** (backslash) to hide or show the driving HUD. The HUD works in
Normal, Sport and Manual, showing the current mode, gear, speed, RPM segments
and throttle; it only appears while seated in a vehicle. When the revs first
hit 95% of the redline, only the red zone of the RPM bar flashes; the rest of
the HUD keeps its normal colors.

Menu values:

- **Drive mode** — Normal, Sport or Manual.
- **Min shift RPM** — target at zero throttle (default 0.32).
- **Max shift RPM** — target at full throttle (default 0.85).
- **Throttle floor** — below this the gearbox is left alone (default 0.08).
- **Hold first gear** — off by default; on can stop the car pulling away.
- **Upshift button / Downshift button** — press Enter, then the button you want.
- **Show HUD** — show or hide the driving overlay.

The binding accepts any key ViceHook reports, including standard pad buttons
(A/B/X/Y, LB/RB, d-pad). Extra paddles such as L4/R4 are not standard XInput
buttons; if the menu does not show them when pressed, map L4/R4 to keyboard
keys in the controller's own software, then bind those keys here.

Values save to `SportShifts.ini` next to `SportShifts.asi` when changed and
load at the next start.

## Build

Requires Visual Studio 2022 (x64 C++ workload) and CMake 3.21+.

```bash
git clone --depth 1 https://github.com/0x000NULL/vicehook.git "$TMPDIR/vicehook-src"
cp -r "$TMPDIR/vicehook-src/template/SDK" ./SDK
git clone --depth 1 --branch v1.3.4 https://github.com/TsudaKageyu/minhook.git vendor/minhook

cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The plugin is `build/Release/SportShifts.asi`. The test target covers only the
gear-hold policy; it cannot prove the game hook works.

## Log and troubleshooting

ViceHook writes `ViceHook.log` beside `ViceHook.dll`. Lines beginning
`SportShifts:` show whether the hook installed:

- `SportShifts: gearbox hook installed` — ready.
- `SportShifts: unsupported game build` / `gearbox prologue mismatch` — refused;
  the offsets are for build `1.0.2.1` only. Do not force it.
- `SportShifts: MH_* failed` — MinHook could not install the detour.

If the car still shifts early, check that an analog trigger is connected and
that the plugin is in Sport mode (F12). The plugin needs a few part-throttle
frames to identify the player's gearbox after loading.

## Limits

- The game build is locked. A game update changes the function RVA/prologue and
  the plugin will refuse to install rather than patch a guessed address.
- Do not combine with Manual-6 or any other mod that controls the gearbox or
  clutch.
- Hot reload is supported through ViceHook's unload handler; do not downgrade
  ViceHook below 0.10.0.
- Automatic Sport mode only. Manual shifting is not included; use Manual-6 for
  that.

## Licence and credits

GPL-3.0-or-later. The gearbox function RVA, struct offsets and player-gearbox
identification method are taken from the reverse-engineering notes of
[jackonick/Manual-6](https://github.com/jackonick/Manual-6) (GPL-3.0-or-later).
No Manual-6 code is included; only constants and the documented mechanism.
ViceHook is MIT; MinHook is BSD-2-Clause.
