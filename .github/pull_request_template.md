## What this changes

One feature or one fix. Say what a player sees differently.

## What was run

- [ ] `cmake --build build --config Release` — clean, no warnings
- [ ] `ctest --test-dir build -C Release --output-on-failure` — paste the last line
- [ ] `clang-format --dry-run --Werror src/*.cpp src/*.h tests/*.cpp` — prints nothing

## What was driven

Which vehicle, roughly how fast, which drive mode and traction mode, the frame rate if the fault
only shows at a low one, and what you watched for. `ctest` passing is not a drive.

## Notes for the reviewer

Anything not finished, anything you were unsure about, and the files that deserve a second look.
