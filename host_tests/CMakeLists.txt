# Plain CMake project: builds repeater_core with the PC compiler and runs unit tests.
#   cmake -S host_tests -B host_tests/build -G Ninja && cmake --build host_tests/build && ctest --test-dir host_tests/build --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(ohr100_host_tests C)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
enable_testing()

add_library(repeater_core ../components/repeater_core/repeater_core.c)
target_include_directories(repeater_core PUBLIC ../components/repeater_core/include)
target_compile_options(repeater_core PRIVATE -Wall -Wextra -Werror)

add_executable(test_timer test_timer.c)
target_link_libraries(test_timer repeater_core)
add_test(NAME timer COMMAND test_timer)
