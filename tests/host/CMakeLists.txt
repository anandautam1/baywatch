cmake_minimum_required(VERSION 3.16)
project(baywatch_host_tests C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# System GoogleTest if present (CI: libgtest-dev), else download it.
find_package(GTest QUIET)
if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

add_executable(host_tests
    test_motion.cpp
    test_pinmaps.cpp
    test_lifx.cpp
    ${ROOT}/components/lifx/lifx.c
    ${ROOT}/components/lifx/lifx_lights.c
    ${ROOT}/components/motion/motion.c
    ${ROOT}/components/m5cam_board/m5cam_board.c)
target_include_directories(host_tests PRIVATE
    ${ROOT}/components/lifx/include
    ${ROOT}/components/motion/include
    ${ROOT}/components/m5cam_board/include)
target_compile_options(host_tests PRIVATE -Wall -Wextra -Werror)
target_link_libraries(host_tests PRIVATE GTest::gtest_main)

enable_testing()
include(GoogleTest)
gtest_discover_tests(host_tests)
