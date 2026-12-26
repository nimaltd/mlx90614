# The host tests, a CMake project of their own: python test/run_tests.py builds
# and runs them. The CMakeLists.txt at the top of the repository is the one for
# your application, and has nothing of the tests.
cmake_minimum_required(VERSION 3.16)
project(mlx90614_tests LANGUAGES C)
enable_testing()

# mlx90614 as the tests build it. The stub main.h stands in for your project's,
# and the osal in fake/ for the real one. mlx90614 reaches the RTOS only through
# osal_pause(), which the test file makes a sleep to the next tick, as with an
# RTOS, or nothing, as bare metal, so there is no build per RTOS: those are
# osal's tests to run. mlx90614 has no settings, so there is one build.
add_library(mlx90614 STATIC ../src/mlx90614.c)
target_include_directories(mlx90614 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
    ${CMAKE_CURRENT_SOURCE_DIR}/stub
    ${CMAKE_CURRENT_SOURCE_DIR}/fake)
target_compile_features(mlx90614 PUBLIC c_std_11)

# Unity is vendored in test/unity. It is third party code, so it is built as its
# own target and is deliberately left out of this project's -Werror.
add_library(unity STATIC unity/unity.c)
target_include_directories(unity PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/unity)

# The test file has a chip, an I2C and a clock of its own.
add_executable(test_mlx90614 test_mlx90614.c)
target_link_libraries(test_mlx90614 PRIVATE mlx90614 unity)
if(NOT WIN32)
    target_link_libraries(test_mlx90614 PRIVATE m)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set(MLX90614_WARNINGS -Wall -Wextra -Wpedantic -Werror -Wundef -Wformat -Wformat-security)
    target_compile_options(mlx90614 PRIVATE ${MLX90614_WARNINGS})
    target_compile_options(test_mlx90614 PRIVATE ${MLX90614_WARNINGS})
endif()

add_test(NAME mlx90614 COMMAND test_mlx90614)
