set(srcs "app_main.c" "desk_ble.c" "settings.c" "wifi.c" "web.c" "daylog.c" "display.c" "button.c" "ota.c" "led.c")
set(reqs linak bt nvs_flash esp_wifi esp_netif esp_event esp_http_server esp_timer json
         esp_lcd esp_driver_i2c esp_driver_gpio mdns app_update esp_app_format)
# Matter: requirements are resolved before Kconfig values exist, so the
# variant comes from the project (-D DESK_MATTER=1, see ../CMakeLists.txt).
if(DEFINED ENV{BAYWATCH_DESK_MATTER})
    list(APPEND reqs esp_matter)
endif()
if(CONFIG_DESK_MATTER)
    if(NOT DEFINED ENV{BAYWATCH_DESK_MATTER})
        message(FATAL_ERROR "CONFIG_DESK_MATTER needs the Matter build: just desk-build matter")
    endif()
    list(APPEND srcs "matter.cpp")
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "."
    REQUIRES ${reqs}
)
if(CONFIG_DESK_MATTER)
    target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")
    set_property(TARGET ${COMPONENT_LIB} PROPERTY CXX_STANDARD 17)
endif()

# The page: trimmed and gzipped at build time (tools/pack_page.py), sent as is.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(python PYTHON)
    set(page "${CMAKE_CURRENT_LIST_DIR}/web/index.html")
    set(pack "${CMAKE_CURRENT_LIST_DIR}/../tools/pack_page.py")
    set(page_gz "${CMAKE_CURRENT_BINARY_DIR}/index.html.gz")
    add_custom_command(OUTPUT "${page_gz}" COMMAND ${python} "${pack}" "${page}" "${page_gz}"
        DEPENDS "${page}" "${pack}" COMMENT "Packing the desk page" VERBATIM)
    add_custom_target(desk_page DEPENDS "${page_gz}")
    target_add_binary_data(${COMPONENT_LIB} "${page_gz}" BINARY DEPENDS desk_page)
endif()

# Fast tuning (../tune.conf): generated at build time into the build
# directory; only led.c includes desk_tune.h, so changing a value recompiles
# one file and relinks (no reconfigure, no sdkconfig.h change).
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
idf_build_get_property(build_dir BUILD_DIR)
set(tune_conf "${CMAKE_CURRENT_LIST_DIR}/../tune.conf")
set(tune_h "${build_dir}/tune/desk_tune.h")
add_custom_command(
    OUTPUT "${tune_h}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${build_dir}/tune"
    COMMAND ${CMAKE_COMMAND} -DIN=${tune_conf} -DOUT=${tune_h}
            -P "${CMAKE_CURRENT_LIST_DIR}/../tools/gen-tune.cmake"
    DEPENDS "${tune_conf}" "${CMAKE_CURRENT_LIST_DIR}/../tools/gen-tune.cmake"
    COMMENT "tune.conf -> desk_tune.h"
    VERBATIM)
add_custom_target(desk_tune DEPENDS "${tune_h}")
add_dependencies(${COMPONENT_LIB} desk_tune)
target_include_directories(${COMPONENT_LIB} PRIVATE "${build_dir}/tune")
set_source_files_properties(led.c PROPERTIES OBJECT_DEPENDS "${tune_h}")
endif()
