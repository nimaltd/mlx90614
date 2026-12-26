cmake_minimum_required(VERSION 3.16)

# For a CMake project that does not use libnima. In your CMakeLists.txt:
#
#   add_subdirectory(osal)
#   add_subdirectory(mlx90614)
#   target_link_libraries(${CMAKE_PROJECT_NAME} nimaltd::mlx90614)
#
# INTERFACE on purpose, the same kind of target libnima writes: mlx90614.c is
# compiled as part of your own target, so it finds main.h and the HAL with your
# include paths and defines. The host tests are a project of their own, in test/.

add_library(mlx90614_lib INTERFACE)
add_library(nimaltd::mlx90614 ALIAS mlx90614_lib)

target_sources(mlx90614_lib INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src/mlx90614.c)
target_include_directories(mlx90614_lib INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(mlx90614_lib INTERFACE c_std_11)

# mlx90614_read() waits through osal. Add it to the build as well, with
# add_subdirectory(osal), before or after this one.
target_link_libraries(mlx90614_lib INTERFACE nimaltd::osal)
