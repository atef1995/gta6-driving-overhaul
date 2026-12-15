cmake_minimum_required(VERSION 3.21)
project(SportShifts C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()
add_executable(policy_tests tests/policy_test.cpp)
target_include_directories(policy_tests PRIVATE src)
add_test(NAME policy_tests COMMAND policy_tests)
