cmake_minimum_required(VERSION 3.21)
project(DrivingOverhaul C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(minhook STATIC
    vendor/minhook/src/buffer.c
    vendor/minhook/src/hook.c
    vendor/minhook/src/trampoline.c
    vendor/minhook/src/hde/hde64.c)
target_include_directories(minhook PUBLIC
    vendor/minhook/include
    vendor/minhook/src)
target_compile_options(minhook PRIVATE /W3)
target_compile_definitions(minhook PRIVATE _CRT_SECURE_NO_WARNINGS)

add_library(DrivingOverhaul SHARED
    src/plugin.cpp
    src/settings.cpp
    src/telemetry_log.cpp
    src/vehicle_probe.cpp
    src/config.cpp
    src/dev_hud.cpp
    src/engine_hook.cpp
    src/hood_cam.cpp
    src/hud_draw.cpp
    src/plugin_state.cpp
    src/hud_styles.cpp
    src/menu.cpp
    src/update.cpp
    src/update_check.cpp)
set_target_properties(DrivingOverhaul PROPERTIES
    SUFFIX ".asi"
    OUTPUT_NAME "DrivingOverhaul")
target_include_directories(DrivingOverhaul PRIVATE
    SDK/inc
    src)
target_link_libraries(DrivingOverhaul PRIVATE
    "${CMAKE_SOURCE_DIR}/SDK/lib/ViceHook.lib"
    minhook
    winhttp)
target_compile_definitions(DrivingOverhaul PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
target_compile_options(DrivingOverhaul PRIVATE /W4 /WX /utf-8)

enable_testing()
add_executable(policy_tests tests/policy_test.cpp)
target_include_directories(policy_tests PRIVATE src)
add_test(NAME policy_tests COMMAND policy_tests)

add_executable(assists_tests tests/assists_test.cpp)
target_include_directories(assists_tests PRIVATE src)
add_test(NAME assists_tests COMMAND assists_tests)

add_executable(hood_camera_tests tests/hood_camera_test.cpp)
target_include_directories(hood_camera_tests PRIVATE src SDK/inc)
add_test(NAME hood_camera_tests COMMAND hood_camera_tests)

add_executable(camera_profiles_tests tests/camera_profiles_test.cpp)
target_include_directories(camera_profiles_tests PRIVATE src SDK/inc)
add_test(NAME camera_profiles_tests COMMAND camera_profiles_tests)

add_executable(hold_repeat_tests tests/hold_repeat_test.cpp)
target_include_directories(hold_repeat_tests PRIVATE src SDK/inc)
add_test(NAME hold_repeat_tests COMMAND hold_repeat_tests)

add_executable(fps_cost_tests tests/fps_cost_test.cpp)
target_include_directories(fps_cost_tests PRIVATE src SDK/inc)
add_test(NAME fps_cost_tests COMMAND fps_cost_tests)

add_executable(update_tests tests/update_test.cpp src/update.cpp)
target_include_directories(update_tests PRIVATE src)
add_test(NAME update_tests COMMAND update_tests)

add_executable(telemetry_tests tests/telemetry_test.cpp)
target_include_directories(telemetry_tests PRIVATE src)
add_test(NAME telemetry_tests COMMAND telemetry_tests)

add_executable(launch_control_tests tests/launch_control_test.cpp)
target_include_directories(launch_control_tests PRIVATE src)
add_test(NAME launch_control_tests COMMAND launch_control_tests)

add_executable(launch_run_tests tests/launch_run_test.cpp)
target_include_directories(launch_run_tests PRIVATE src)
add_test(NAME launch_run_tests COMMAND launch_run_tests)

add_executable(wheel_slip_tests tests/wheel_slip_test.cpp)
target_include_directories(wheel_slip_tests PRIVATE src)
add_test(NAME wheel_slip_tests COMMAND wheel_slip_tests)

add_executable(run_log_tests tests/run_log_test.cpp)
target_include_directories(run_log_tests PRIVATE src)
add_test(NAME run_log_tests COMMAND run_log_tests)

add_executable(brake_run_tests tests/brake_run_test.cpp)
target_include_directories(brake_run_tests PRIVATE src)
add_test(NAME brake_run_tests COMMAND brake_run_tests)

add_executable(game_state_tests tests/game_state_test.cpp)
target_include_directories(game_state_tests PRIVATE src)
add_test(NAME game_state_tests COMMAND game_state_tests)

add_executable(brakes_tests tests/brakes_test.cpp)
target_include_directories(brakes_tests PRIVATE src)
add_test(NAME brakes_tests COMMAND brakes_tests)

add_executable(pad_buttons_tests tests/pad_buttons_test.cpp)
target_include_directories(pad_buttons_tests PRIVATE src)
add_test(NAME pad_buttons_tests COMMAND pad_buttons_tests)

add_executable(slip_ratio_tests tests/slip_ratio_test.cpp)
target_include_directories(slip_ratio_tests PRIVATE src)
add_test(NAME slip_ratio_tests COMMAND slip_ratio_tests)

add_executable(hud_dial_tests tests/hud_dial_test.cpp)
target_include_directories(hud_dial_tests PRIVATE src)
add_test(NAME hud_dial_tests COMMAND hud_dial_tests)

add_executable(menu_help_tests tests/menu_help_test.cpp)
target_include_directories(menu_help_tests PRIVATE src)
add_test(NAME menu_help_tests COMMAND menu_help_tests)

add_executable(hud_text_tests tests/hud_text_test.cpp)
target_include_directories(hud_text_tests PRIVATE src)
add_test(NAME hud_text_tests COMMAND hud_text_tests)

add_executable(settings_tests tests/settings_test.cpp src/settings.cpp)
target_include_directories(settings_tests PRIVATE src)
target_compile_options(settings_tests PRIVATE /W4 /WX /utf-8)
target_compile_definitions(settings_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
add_test(NAME settings_tests COMMAND settings_tests)

# Development deploy. A normal build never writes outside this tree; this target
# copies the plugin into a runner's mods folder so a test build is one command
# away. The folder is a cache variable, so another runner needs no edit here:
#   cmake -S . -B build -DDRIVINGOVERHAUL_MODS_DIR="B:/LarpRunners/vodka/mods"
#   cmake --build build --config Release --target deploy
# copy_if_different keeps the file's timestamp when nothing changed. The game
# loads the plugin from a copy under %TEMP%, so the copy itself succeeds while
# the game is running, but the new build only takes effect on the next launch.
set(DRIVINGOVERHAUL_MODS_DIR "B:/LarpRunners/larp-more-better/mods"
    CACHE PATH "Runner mods folder the deploy target copies DrivingOverhaul.asi into")

add_custom_target(deploy
    # A Debug build is never what the game should load, and this target defaults
    # to the Debug config when --config is left out: say so before anything lands.
    COMMAND ${CMAKE_COMMAND} -E echo
            "$<IF:$<CONFIG:Debug>,refusing to deploy a Debug build - rerun with --config Release,deploying $<TARGET_FILE:DrivingOverhaul>>"
    COMMAND ${CMAKE_COMMAND} -E $<IF:$<CONFIG:Debug>,false,true>
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DRIVINGOVERHAUL_MODS_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:DrivingOverhaul>"
            "${DRIVINGOVERHAUL_MODS_DIR}/DrivingOverhaul.asi"
    COMMAND ${CMAKE_COMMAND} -E echo
            "deployed $<TARGET_FILE:DrivingOverhaul> -> ${DRIVINGOVERHAUL_MODS_DIR}/DrivingOverhaul.asi"
    DEPENDS DrivingOverhaul
    VERBATIM
    COMMENT "Deploying DrivingOverhaul.asi to ${DRIVINGOVERHAUL_MODS_DIR}")
