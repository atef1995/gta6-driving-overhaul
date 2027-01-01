# Driving Overhaul

A GTA VI `.asi` plugin for ViceHook that stops the automatic gearbox upshifting
too early at part throttle, adds configurable traction and stability assists,
and provides an F11 driving HUD.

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
- ViceHook 0.20.0 or newer, or VISE with its ViceHook compatibility bridge
  (`ViceHook.dll` in `compat/` or `plugins/`). Anything ViceHook added after
  0.20 (`drawLine`, `drawPoly`, `drawTextFont`, `showNotification`,
  `unloadHandlerRegister`, `gameFieldGet`) is resolved by name at first use, so
  an older loader runs the plugin without that one convenience instead of
  failing to load with Windows error 127.
- An analog controller. The plugin identifies the player's gearbox by matching
  the gearbox update's throttle to the pad's right trigger. On VISE the pad
  bridge is sometimes empty, so the plugin also reads the vehicle's throttle
  control directly and uses that when it is present.
- Offline single-player only.

## Install

Copy `DrivingOverhaul.asi` next to `ViceHook.dll` in the layer's mods folder. For
VODKA that is the `mods` folder beside `vodka.exe` (or `%LARP_MODS_DIR%` when
set).

The picture styles read their artwork from that same folder. The release archive
ships it, so copy these beside the `.asi` too: `dial_m5.png` (M5 dial),
`dial_cluster.png` (BMW M5 cluster), `dial_tacho.png` (M5 twin's tacho),
`dial_amg.png` (AMG dial), `dial_amg2.png` (AMG cluster), `dial_audi.png` (Audi
dial), `engine_light.png` (the
lit check-engine icon), `engine_light_off.png` (the same icon unlit, which the
printed clusters show while the engine is healthy) and `handbrake_light.png` (the
(P) brake lamp). A missing dial file logs one line and leaves that style blank; a
missing lamp icon falls back to a drawn silhouette rather than losing the light,
and either can be replaced with any picture of the same shape.

Start the game. Press **F12** to cycle Normal -> Sport -> Manual.
- **Normal** leaves the gearbox stock.
- **Sport** holds automatic upshifts to the throttle-scaled RPM target.
- **Manual** holds the selected gear; the upshift and downshift buttons are
  configurable (PageUp/PageDown by default) and the pad's **B** and **X**
  shift as well, so Manual is playable on a controller alone. The game's own
  clutch and shift timing still work. A downshift that would go past 115% of
  the redline is refused (a notification shows).

Press **F11** for the settings menu:

- Up/Down selects a row.
- Left/Right changes the value.
- Enter toggles Sport mode, Hold first gear, Show HUD, Traction control,
  Stability control, Launch control, starts HUD or hood-camera key binding, runs
  Reset defaults, or starts binding the selected shift button.
- While binding, press the key or controller button you want; Escape cancels.
- Backspace or F11 closes.

Press the configured HUD key (default **F9**) to hide or show the driving HUD. Press the configured hood-camera key (default **F10**) while seated to switch to the hood view; press it again, leave the car, or unload the plugin to return to the normal camera. While the hood view is on, hold **RS** (right stick click) to switch to a rear view mounted on the car's trunk, and release it to return to the hood. In the hood or rear view, push the right stick **left or right** to pan the view either side of centre.
On a motorbike the camera mounts on the bike's own screen, handlebars or fork tops instead of a car's lid, because a two-wheeler has none of those bones.

Three more views sit beside it, each with its own key and its own saved placement for every car you use it in:

- **Seat view** (default **F8**) — the eye in the driver's seat. The game is put into its own first-person mode, which draws the dashboard and puts your hands on the wheel, and the head bone is shrunk so braking cannot lean his face into the lens. The view cannot be pushed behind the seat's back, where the player's chest is.
- **Interior view** (default **F5**) — the same cabin, anywhere you place it: a camera on the console or the mirror. Same first-person mode, no head shrinking.
- **Chase view** (default **F3**) — behind the car, turning with its heading and ignoring the body's roll. The distance is measured from the car's own tail, in four steps on the Controls page (Close, Normal, Far, Long).
- **First-person view** (default **F6**) — flips the game's own first-person mode with no camera of ours, the way out of a first-person car.

Pressing one camera key while another view is on switches straight to it. All of them take the same right-stick pan and the RS look-back, and every placement is saved per car: tune it once with the dev keys and that car remembers it. One thing players will notice: when the game is busy the views can stutter for a single frame a few times a second, because the loader runs plugin code about 25 times a second while the game draws 30, and the camera cannot be moved in a frame that runs no code.

Two more cameras sit inside the car, each on its own key (default **F8** for the seat view, **F5**
for the interior view). Neither hangs off a vehicle bone: they are the car's centre plus a placement
in the car's own frame, riding the suspension. The first time you use one in a car that has no saved
placement, it is anchored on your own head instead of on a default picked in a different car, so a
right-hand-drive car, a truck's high cab or a body the mod has never seen still starts at the seat
rather than in the door. The placement it chose is written to `DrivingOverhaul.ini`
(`cam_seat_0x<model>` / `cam_interior_0x<model>`), and dev mode moves it from there.

The HUD works in
Normal, Sport and Manual, showing the current mode, gear, speed, RPM segments
and throttle; it only appears while seated in a vehicle. Compact **TC** and
**SC** chips show the active assist mode (`D` default, `N` normal, `S` sport,
`OFF`). Those chips double as dashboard lamps: dim while armed, bright amber and flashing
while that assist is actually correcting the car (wheels spinning, or the car sliding), and
never lit on `D` or `OFF`. When the revs first hit 95% of the redline, only the red zone of the
RPM bar flashes; the rest of the HUD keeps its normal colours.

Menu values:

The F11 menu is seven tabs — **Drive**, **Assists**, **Brakes**, **Display**,
**Controls**, **System** and **Log**. Press **Tab** to change tab, **Up/Down** to
select, **Left/Right** to change a value, and **Enter** to toggle or bind a key.
Whatever row is selected gets a short explanation under the panel, so a setting
like `TC cut Normal` says what it does without a trip to this file.

The menu works on the pad alone: **B + A** opens and closes it, **A** is Enter,
**D-pad up/down** selects a row, **D-pad left/right** changes its value and
**B + D-pad left/right** switches tabs. **F11** and **Tab** do the same from the
keyboard. While the menu is open those pad presses are kept from the game, and
each one acts once however long it is held.

Edits need a car. On foot the pad only opens and closes the menu, so a d-pad press
while walking cannot change the drive mode or the assists behind your back; the footer
says so when the menu is open outside a vehicle. The keyboard still edits anywhere, and
the driving bindings (mode, assists, shifts) are vehicle-only too.

The bumpers are deliberately unused for the menu: ViceHook can only keep the
d-pad, **A** and **B** from the game, so **RB fires the weapon on foot** and every
bumper-driven menu action would be a shot. Binding a *keyboard* key still needs
the keyboard, so A on such a row says so instead of sitting on "Press...".

**Drive** — the gearbox and its keys:

- **Drive mode** — Normal, Sport or Manual.
- **Min shift RPM** — target at zero throttle (default 0.32).
- **Max shift RPM** — target at full throttle (default 0.85).
- **Throttle floor** — below this the gearbox is left alone (default 0.08).
- **Hold first gear** — off by default; on can stop the car pulling away.
- **Upshift key / Downshift key** — press Enter, then the key you want
  (default Page Up / Page Down).

**Assists** — traction, stability and launch:

- **Traction control** — Default, Normal, Sport or Off. Wheelspin is read from
  the wheels themselves: a driven wheel's road speed (rotation × radius) against
  the car's, through ViceHook's per-wheel data, so a lit tyre is caught from a
  standstill instead of only above 20 km/h. On a loader without that export it
  falls back to the rpm/speed differential, and the log says which is live
  (`wheel slip from 2 driven wheels` / `wheel slip from rpm/speed`). The cut
  matches the spin: a spin just past the trigger gets a light trim, and only a
  full burnout reaches the configured depth. That curve was measured — cutting
  to 0.25 at the trigger cost 0.25 s to 100 km/h and 0.55 s through 100-200 on a
  car that had grip.
- **TC slip trigger** — how far a driven wheel must outrun the road before
  traction control cuts, 0.05–0.50 (default 0.05, the most protective end). The
  cut it applies is light at the trigger and deep only at a full burnout, so a
  low trigger keeps the tyres hooked without throwing the run away. Raise it to
  spend less time cutting and more time spinning.
- **Stability control** — Default, Normal, Sport or Off. Trims up to 55% of
  torque at full cut, reaching that 12° past the slip threshold (Normal 5°,
  Sport 9°). It was 35% and 18° until the telemetry showed it firing on 31% of
  moving frames while trimming only 15% of torque — enough to log, not enough to
  feel.
- **Launch control** — off by default. With it on, hold **LT + RT** at a
  standstill to hold the revs on the launch RPM; the exhaust crackles while it
  holds. Release LT with RT still held to launch; release RT first and the
  attempt is cancelled. After the launch it trims power whenever the driven
  wheels lose traction (until about 16 m/s, or until you lift) so the car pulls
  away without a burnout.
- **Launch RPM** — revs launch control holds, as a share of the redline
  (default 0.60, range 0.20-0.90). The low end is near idle, so the limiter holds
  the engine barely above a standstill — useful for comparing a soft launch
  against a hard one on the same road.
- **Every launch is timed**, quietly: the run starts when the brake comes up and
  keeps going while you stay on the throttle, past the end of launch control,
  until you lift or pass 210 km/h. The Log tab keeps the bests either way; turn
  on **Timing log** (Display) to also get a notification and a log line per run —
  `Launch grip 0.45 @ 0.60 RPM: 0-100 km/h 3.23 s, 100-200 8.10 s, 95 m (Sport,
  TC Normal)`. 0-100 is what the tyres gave away, 100-200 is the pull once the
  car is rolling. With the telemetry log on, the same runs are in the CSV
  (`launch_grip` column).
- **Launch grip** — scales the car's own low-speed traction loss while a launch
  is armed, holding or launching, so the driven wheels bite instead of smoking
  the tyres (default 0.45, range 0.10-1.00; `Stock` writes nothing). It is the
  game's handling value for that car, written through ViceHook's per-car
  handling fields and put back the moment the launch ends — a loader older than
  ViceHook 0.29.2 logs `launch grip unavailable` and leaves the launch exactly
  as it was.
- **TC cut Normal / TC cut Sport** — engine power multiplier when traction is lost; lower is a stronger cut.
- **SC slip Normal / SC slip Sport** — slip angle in degrees before stability control trims power; lower intervenes earlier.

**Brakes**:

- **Brake strength** — 0.50-3.00 (stock 1.00) scales the car's own brake force,
  so above 1.00 the extra stopping power is real deceleration in the game's own
  physics rather than a speed drain. On a loader without the per-car handling
  fields (before ViceHook 0.29.2) it falls back to multiplying the brake input
  and bleeding velocity, and the log says which path is live.
  **Past about 1.50 the tyres are the limit**: measured from 100 km/h, 1.00 stops
  in 21.4 m, 1.50 in 18.4 m, 2.05 in 19.7 m and 3.00 back at 21.4 m — over-braking
  locks the wheels and lengthens the stop. The log prints `brake force X -> Y` once
  per car, so a strength that does nothing can be told from one the loader refused.
- **Brake boost** — on by default. Strength above 1.50 keeps biting by trimming
  speed, which is how the same numbers behaved before the car's own brake force
  was used. Turn it off for authentic brakes: then 1.50 is the strongest setting
  and above it nothing changes, because the tyres are already the limit.
- **Brake bias** — -1.00 rear to +1.00 front (stock 0.00) moves the car's own
  front/rear brake split; past -0.35 it also pulses the handbrake for rotation.
  Measured on one car: the stock split stops shortest, and moving it either way
  costs distance (+0.50 was 6.5% longer, -0.50 9.3% longer, part of that from the
  handbrake pulse). So this is a balance tool, not a stopping-distance one — the
  stop timer will always favour bias 0.00.
- **Every stop is timed**, quietly: brake from above 95 km/h and the stop is
  measured, and the Log tab keeps the best. With **Timing log** on you also get
  `Brake 110-0: 25.9 m in 1.75 s, 21.2 m from 100 (strength 1.00, bias +0.00)`.
  The `from 100` figure is the stop normalised to 100 km/h, because stops that
  began at different speeds cannot be compared by distance. Lifting the pedal
  cancels the run.

**Display** — the overlay and its logging:

- **Show HUD** — show or hide the driving overlay.
- **The overlay steps aside when you are not driving.** ViceHook reports the game
  state (map, phone, cutscene, pause menu, shop menu, switching, dead, loading,
  fading), and while one of those is on the HUD is not drawn and the assists stop
  writing to the car. The log says when it happens and why, once per transition:
  `hud hidden (state 0x8 map)` / `hud shown (state 0x0)`. Those bits are read from
  the game's code rather than confirmed in a test run, so that line is how you
  find out whether a given state is detected on this build. The phone needs
  ViceHook's watch armed first (`phoneScreenOpen`, 0.24+), which the plugin does on
  its first read; without that the phone is invisible to the state and the HUD
  keeps drawing over it.
- **HUD key** — press Enter, then the key you want (default F9).
- **Hood camera key** — press Enter, then the key you want (default F10).
- **HUD style** — Bar, Gauge (round dial with a needle, smooth ring and redline
  band), or one of the picture styles: **M5 dial**, **BMW M5 cluster**,
  **M5 twin** (the default), **AMG dial** and **AMG cluster**. Gauge and the
  picture styles use ViceHook's line and polygon calls, so they need 0.16 or
  newer; on an older loader they draw nothing and log why. Every style shows the
  drive mode and the gear as one field (`D`, `S`, `M1`, `MR`); AMG dial draws it
  inside the tacho, and AMG cluster rings the matching letter of its printed
  R/N/S/P/D selector and puts the digital speed, the game clock, the manual gear,
  the parking-brake lamp and the TC/SC lights on the centre screen.
- **Speed unit** — Auto (the game's own setting), KM/H or MPH for the HUD speed.
- **Telemetry log** — Yes/No. While seated, writes `DrivingOverhaul-telemetry.csv` next to the INI at 10 Hz.
- **Dev mode** — Yes/No. When enabled, the hood-camera offsets and the TC/SC and
  AMG-gear position editors are live.

**Controls** — the pad bindings:

- **Mode pad** — pad button that cycles the drive mode in game (default
  **RB**; LB, RS, LS, Y, B, X, A, D-pad down/up/left/right or Off).
- **TC pad** — pad button that cycles traction control (default **D-pad
  down**).
- **SC pad** — pad button that cycles stability control (default **D-pad
  right**).
- **Upshift pad / Downshift pad** — pad buttons for the Manual gearshift
  (default **B** up, **X** down). They only act in Manual mode and shift one
  gear per press, with no repeat while the button is held.

The five pad bindings fire on a fresh press only, and are ignored while the F11
menu is open, while launch control has the car and while you are on foot. The
three settings buttons also carry a 250 ms guard so a held button toggles once.
One action per pad button: binding a button that another action already uses
moves the later row to the next free button and says so in a notification. The
settings keep their buttons, so mode stays on **RB** and a settings file written
before the shifts existed loads unchanged.

**System**:

- **Reset defaults** — restores all settings.

**Log** — the session's timed launches:

- **Best 0-100** — quickest launch of the session, with the values that set it
  underneath: **grip / RPM** (the launch grip row and the launch RPM target) and
  **mode / TC** (drive mode and traction mode). `--` until a run reaches 100.
- **Best 100-200** — quickest rolling pull, with its own values, because the
  run that wins this is usually not the one that wins the launch.
- **Best 100-0** — strongest stop of the session, shown as the distance it would
  take from 100 km/h, with the brake strength and bias that set it.
- **Runs** — how many launches were timed. A launch lifted before 60 km/h does
  not count.
- **Clear runs** — forget both bests and start again (session only; the log is
  not written to disk).

Nothing on this tab is editable, so Left/Right and Enter do nothing except on
**Clear runs**. Use it to compare: set a value, launch, read the number against
the values printed beside it.

### Telemetry log

Enable **Telemetry log** in F11, then drive. The CSV contains:

`time_ms, model, speed_mps, speed_kph, rpm_share, throttle, brake, handbrake,
steer, gear, first_gear, slip_deg, wheel_traction, tc_mode, sc_mode,
power_scale, stability_cut, hood_camera, launch_state`

It is written next to `DrivingOverhaul.ini` as
`DrivingOverhaul-telemetry.csv`, 10 samples per second while seated. Use it to
compare TC Normal/Sport/Off and to check whether an assist is actually changing
the car instead of relying on feel.

### Dev mode: camera placement and TC/SC lamp positions

Enable **Dev mode** in the F11 menu, then sit in a car. The top-left overlay shows
the model hash and the current offsets (the dev keys act on whichever camera is
on, and each car keeps what you set for it):

- `U` / `J` — forward / back
- `H` / `K` — left / right
- `I` / `N` — up / down

Each key changes the offset by 0.01 m and saves immediately to
`DrivingOverhaul.ini` as `hood_offset_forward`, `hood_offset_side` and
`hood_offset_up`. The defaults are `0.05`, `0.00`, `0.15`.
On a bike the same three offsets apply to whichever bike bone the camera found; the log names it (`hood camera bike bone windscreen ...`). Dev mode also prints one `hood camera probe:` line per candidate bone, which is how a model with unusual bone names is identified without rebuilding.

The same overlay places every readout the picture styles draw for you: the **TC**
and **SC** warning lights (M5 dial, BMW M5 cluster, M5 twin, AMG cluster), the
**check-engine light** (lit when the engine has taken damage, unlit while it is
healthy), the
gear field (AMG dial, AMG cluster), the **clock** (BMW M5 cluster, M5 twin, AMG
cluster), the **digital speed**, **P** brake lamp and **fuel bar** (AMG cluster)
and every **needle** (M5 dial 1, BMW M5 cluster 3, the others 2). Press `T`
to step through the readouts the active style has, the arrow keys to move the
selected one in 0.002 steps, and `-` / `+` to change its size — text height for a
readout, needle length for a needle. The overlay prints all three values for the
current item.

Nothing is saved unless you change it: a tuned item is written as
`dev_<item>_x_<style>`, `dev_<item>_y_<style>` and `dev_<item>_s_<style>`
(`dev_tc_x_4`, `dev_speed_s_7`, …), so every style keeps its own placement and
`Reset defaults` clears the lot back to the designed spot. The AMG2 screen
placement tuned on this build is compiled in as the default, so a fresh install
starts from it rather than from the first guess.

### Traction and stability modes

Both assists are independent of the gearbox mode.

- **Default** leaves the game's own handling alone. Driving Overhaul writes nothing.
- **Normal** is the strongest assist. Traction control cuts engine torque when the
  driven wheels spin, at any speed, and limits launch power below 12 m/s; stability
  control damps lateral slide above about 4 degrees.
- **Sport** is a lighter version: less torque cut, higher slip threshold.
- **Off** applies no assist. Traction control also explicitly restores stock
  engine torque (1.0) so a previous cut cannot stick.

Normal and Sport are a scripted assist layer, not the game's factory traction
control. Off means Driving Overhaul is not helping; it does not prove that GTA VI has
no hidden assist of its own. Stability control applies a centre-of-mass lateral
damping force, not per-wheel brakes.

Traction control does not trust two things. `_GET_VEHICLE_WHEEL_TRACTION` returns a
constant 1.0 on this game build, measured over a full 10 Hz telemetry log, so a cut keyed
on it never fires above the launch limiter. The absolute rpm-to-road-speed ratio does not
work either: at full throttle it sits 11-27% above the same gear's part-throttle ratio, in
every gear, because the game's own drivetrain takes up slip under load. A reference learned
at part throttle therefore reports "spinning" during any hard pull, up to and including
top gear at 260 km/h.

What the plugin measures instead is how fast the engine gains against how fast the road
speed does, over a rolling 400 ms window. With grip the two rise together and the
difference is zero; when the tyres break loose the engine climbs faster. That comparison
cancels the load offset, needs no per-car gearing, and ignores a gear change by starting a
fresh window. The cut deepens with the size of the excess, down to 0.05 in Normal, because
a fixed multiplier is ignored by a car that keeps spinning anyway. The `wheelspin` column
in the telemetry log shows when it triggers.

The binding accepts any key ViceHook reports, including standard pad buttons
(A/B/X/Y, LB/RB, d-pad). Extra paddles such as L4/R4 are not standard XInput
buttons; if the menu does not show them when pressed, map L4/R4 to keyboard
keys in the controller's own software, then bind those keys here.

Values save to `DrivingOverhaul.ini` next to `DrivingOverhaul.asi` when changed and
load at the next start. This includes the drive mode (Normal/Sport/Manual),
traction and stability modes, key bindings, HUD visibility, hood-camera offsets
and dev mode. The file is written through a temporary file so a crash during a
save cannot leave it truncated. On startup the plugin asks GitHub for the latest
release once; if it is newer than `0.8.0`, a notification names the available
version. It never downloads or installs anything.

## Build

Requires Visual Studio 2022 (x64 C++ workload) and CMake 3.21+.

```bash
git clone --depth 1 --branch v0.38.0 https://github.com/0x000NULL/vicehook.git "$TMPDIR/vicehook-src"
cp -r "$TMPDIR/vicehook-src/template/SDK/inc" "$TMPDIR/vicehook-src/template/SDK/lib" ./SDK
git clone --depth 1 --branch v1.3.4 https://github.com/TsudaKageyu/minhook.git vendor/minhook

cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The SDK in `SDK/inc` is ViceHook 0.38.0's (tag `v0.38.0`, 2026-12-29), so `main.h`
declares every export up to that release. The plugin still links only the twenty
core ones and resolves the rest by name, which is why it loads on 0.20.0 and later.
Keep the pin: a HEAD clone drifts silently, and `SDK/lib/ViceHook.lib` is gitignored
so a lost build machine cannot show you which SDK it had.
The plugin is `build/Release/DrivingOverhaul.asi`. The test targets cover the
gear-hold policy and the pure traction/stability rules; they cannot prove the
game hook or the assists work in-game.

For the development loop, `deploy` copies the built plugin into a runner's mods
folder. It points at larp-more-better by default; pass another folder once and
the cache keeps it:

```bash
cmake --build build --config Release --target deploy
cmake -S . -B build -DDRIVINGOVERHAUL_MODS_DIR="B:/LarpRunners/vodka/mods"
```

It uses `copy_if_different`, so an unchanged build touches nothing, and a plain
`cmake --build` never writes outside the build tree. The game loads the plugin
from its own copy, so the new `.asi` takes effect on the next launch, not the
running session.

### Formatting and static analysis

The style is in `.clang-format` (4-space indent, 80 columns, attached braces,
includes never reordered) and is enforced with:

```bash
clang-format --dry-run --Werror src/*.cpp src/*.h tests/*.cpp
```

`.clang-tidy` runs the bugprone, performance and clang-analyzer checks, with the
noisy ones listed and justified inside the file. It needs a compile database, and
the Visual Studio generator cannot write one, so use the Ninja generator from a
developer prompt once:

```bat
cmake -S . -B build-tidy -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
```

then `clang-tidy -p build-tidy src/*.cpp`. The MSVC build already runs `/W4 /WX`,
so clang-tidy is for the classes MSVC does not check.

## Log and troubleshooting

ViceHook writes `ViceHook.log` beside `ViceHook.dll`. Lines beginning
`Driving Overhaul:` show whether the hook installed:

- `Driving Overhaul: gearbox hook installed` — ready.
- `Driving Overhaul: unsupported game build` / `gearbox prologue mismatch` — refused;
  the offsets are for build `1.0.2.1` only. Do not force it.
- `Driving Overhaul: MH_* failed` — MinHook could not install the detour.

If the car still shifts early, check that an analog trigger is connected and
that the plugin is in Sport mode (F12). The plugin needs a few part-throttle
frames to identify the player's gearbox after loading.

## Limits

- The AMG2 centre screen reads the digital speed, the game clock and the handbrake
  input. Neither `natives.h` nor ViceHook's game-field table exposes coolant,
  engine or ambient temperature on build `1.0.2.1` (only the units setter
  `_SHOULD_USE_METRIC_TEMPERATURE`), so there is no temperature readout to draw —
  the printed arc on the artwork stays inert. Indicator and headlight state have
  the same problem: `SET_VEHICLE_INDICATOR_LIGHTS` is a setter with no getter, so
  the only lamp the screen can light honestly is the parking brake.
- The game build is locked. A game update changes the function RVA/prologue and
  the plugin will refuse to install rather than patch a guessed address.
- Do not combine with Manual-6 or any other mod that controls the gearbox or
  clutch.
- Hot reload is supported through ViceHook's unload handler; do not downgrade
  ViceHook below 0.10.0.
- The hood camera is a script camera; a cutscene or another camera mod can take
  over temporarily. It restores the gameplay camera on exit and unload.
- Traction control uses the engine torque multiplier; another trainer that
  writes the same value will fight it. Stability control uses a lateral force,
  so a grip/downforce mod will change its feel.
- The unnamed wheel-traction native is calibrated against build `1.0.2.1`. If it
  is unavailable the plugin falls back to the low-speed launch limit.
- Brake assist is skipped while launch control is holding or launching, because
  launch control writes the brake and handbrake inputs itself.
- Launch control needs the gearbox hook (Normal, Sport and Manual all work) and
  only arms below 3 m/s. Its crackle is a torque cut, the same lever a real
  anti-lag cut pulls, so how loud it sounds depends on the car and the game
  build. While it is holding or launching it owns the torque, so traction and
  stability control do not intervene until the launch ends.

## Bugs, ideas and contributions

Bugs and feature requests go through the issue forms in
[`.github/ISSUE_TEMPLATE`](.github/ISSUE_TEMPLATE); the bug form asks for the
`Driving Overhaul:` lines from `ViceHook.log`, which is the only way a fault that
only shows up while driving can be looked at. How to build the plugin, what a pull
request has to come with and the two rules that bite are in
[CONTRIBUTING.md](CONTRIBUTING.md), and participation is covered by the
[Code of Conduct](CODE_OF_CONDUCT.md).

## Licence and credits

GPL-3.0-or-later. The gearbox function RVA, struct offsets and player-gearbox
identification method are taken from the reverse-engineering notes of
[jackonick/Manual-6](https://github.com/jackonick/Manual-6) (GPL-3.0-or-later).
No Manual-6 code is included; only constants and the documented mechanism.
ViceHook is MIT; MinHook is BSD-2-Clause.
