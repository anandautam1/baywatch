# Baywatch Desk: Linak desk hub on a classic ESP32 (decision 0018).
# A separate ESP-IDF project: the camera at the repository root does not
# build it, and it uses only components/linak from the shared components.
cmake_minimum_required(VERSION 3.16)

set(PROJECT_VER "0.1")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/linak")

# Matter variant (just desk-build matter, -D DESK_MATTER=1): the esp-matter
# SDK from the pinned esp-matter Docker image, laid out like esp-matter's
# examples/light, without examples/common (its app_reset and board drivers
# are not used: main/button.c does the factory reset). Its own lock file,
# so the lite build's dependencies.lock stays as it is.
if(DESK_MATTER)
    if(NOT DEFINED ENV{ESP_MATTER_PATH})
        message(FATAL_ERROR "DESK_MATTER needs ESP_MATTER_PATH (use the esp-matter image)")
    endif()
    set(ESP_MATTER_PATH $ENV{ESP_MATTER_PATH})
    set(MATTER_SDK_PATH ${ESP_MATTER_PATH}/connectedhomeip/connectedhomeip)
    list(APPEND EXTRA_COMPONENT_DIRS
         "${MATTER_SDK_PATH}/config/esp32/components"
         "${ESP_MATTER_PATH}/components")
    # Component requirements are worked out before Kconfig values exist:
    # main/CMakeLists.txt reads this to add esp_matter.
    set(ENV{BAYWATCH_DESK_MATTER} 1)
    idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.matter.lock")
endif()

project(baywatch-desk)

if(DESK_MATTER)
    idf_build_set_property(CXX_COMPILE_OPTIONS "-std=gnu++17;-Os;-DCHIP_HAVE_CONFIG_H;-Wno-overloaded-virtual" APPEND)
    idf_build_set_property(C_COMPILE_OPTIONS "-Os" APPEND)
    idf_build_set_property(COMPILE_OPTIONS "-Wno-format-nonliteral;-Wno-format-security" APPEND)
endif()
