# Baywatch Desk: Linak desk hub on a classic ESP32 (decision 0018).
# A separate ESP-IDF project: the camera at the repository root does not
# build it, and it uses only components/linak from the shared components.
cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/linak")

# Matter variant (just desk-build matter): add the esp-matter SDK from the
# pinned esp-matter Docker image.
if(DESK_MATTER)
    if(NOT DEFINED ENV{ESP_MATTER_PATH})
        message(FATAL_ERROR "DESK_MATTER needs ESP_MATTER_PATH (use the esp-matter image)")
    endif()
    set(ESP_MATTER_PATH $ENV{ESP_MATTER_PATH})
    set(MATTER_SDK_PATH ${ESP_MATTER_PATH}/connectedhomeip/connectedhomeip)
    include(${ESP_MATTER_PATH}/examples/common/cmake_common/components_include.cmake)
    list(APPEND EXTRA_COMPONENT_DIRS "${extra_components_dirs_append}"
         "${MATTER_SDK_PATH}/config/esp32/components")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(baywatch-desk)

if(DESK_MATTER)
    idf_build_set_property(CXX_COMPILE_OPTIONS "-std=gnu++17;-Os;-DCHIP_HAVE_CONFIG_H;-Wno-overloaded-virtual" APPEND)
    idf_build_set_property(C_COMPILE_OPTIONS "-Os" APPEND)
    idf_build_set_property(COMPILE_OPTIONS "-Wno-format-nonliteral;-Wno-format-security" APPEND)
endif()
