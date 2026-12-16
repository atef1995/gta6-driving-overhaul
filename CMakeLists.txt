cmake_minimum_required(VERSION 3.21)
project(SportShifts C CXX)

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

add_library(SportShifts SHARED src/plugin.cpp)
set_target_properties(SportShifts PROPERTIES
    SUFFIX ".asi"
    OUTPUT_NAME "SportShifts")
target_include_directories(SportShifts PRIVATE
    SDK/inc
    src)
target_link_libraries(SportShifts PRIVATE
    "${CMAKE_SOURCE_DIR}/SDK/lib/ViceHook.lib"
    minhook)
target_compile_definitions(SportShifts PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
target_compile_options(SportShifts PRIVATE /W4 /WX /utf-8)

enable_testing()
add_executable(policy_tests tests/policy_test.cpp)
target_include_directories(policy_tests PRIVATE src)
add_test(NAME policy_tests COMMAND policy_tests)

add_executable(assists_tests tests/assists_test.cpp)
target_include_directories(assists_tests PRIVATE src)
add_test(NAME assists_tests COMMAND assists_tests)
